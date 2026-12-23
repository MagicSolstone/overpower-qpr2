# Rider skeleton and animations (research, December 2026)

What the game's rider is made of, as far as understood. `tools/anim.py` reads the parts marked (read).

## Files

| File | What it is |
|---|---|
| `Characters\Skeletons\atvrider.skel` (read) | text: `bones 31`, six body parts (head 4-6, torso 0-3, right arm 15-22, left arm 7-14, right leg 23-26, left leg 27-30), six joints (neck, solar plexus, both elbows and knees, each with a root, hinge and end bone: these are the bendable joints) and the left/right bone pairs (`mirror 7, 15` ...) |
| `Characters\Skeletons\atvbike.skel` | text: `bones 1`, no body parts: the bike has one bone, so animations can move the bike too (the `*_bike` files in `Stunts`) |
| `Characters\<Rider>\<RIDER>.bas` (read) | "BAS 1.02": the rest pose. 16 byte header (magic, a stamp, bone count 31) then 31 records of 32 bytes: position (3 floats, metres, +x right), rotation (quaternion x y z w, all identity here), number of children. Bones are stored depth-first, so the parents follow from the child counts: bone 0 is the pelvis (children 1 spine, 23 right leg, 27 left leg), 3 is the base of the neck (children 4 head, 7 left arm, 15 right arm). |
| `Characters\<Rider>\<RIDER>.rom` / `.shm` | the rider's body mesh and shaders; one model for all riders' shapes |
| `Animations\<set>\*.cuban` | "CUBAN 1.02": one animation each. Sets: `Generic` (24: look round, lean, kick start...), `Crashes` (30), `Celebrations`, `Defeats`, `selection_screen` (13) and `Stunts` (62: each trick has a rider file, a `_bike` file for the bike and `_TB` copies, 26 tricks) |

## .cuban (partly understood)

* Header (48 bytes): magic, 4 bytes of leftover memory, then 31 (bones), N (number of keys, 2 to 290), a flag,
  8, 16 (or 8), two counts A and B (sit_up: 32 and 41), 0.
* Body: float blocks, then two small tables of bone numbers (bytes, two per bone, with a bone number
  06 and 0x1f used as "none"). In `sit_up` (2 keys): 2 root values, then a position (x, y, z) for each
  bone from the second one on, then rotation quaternions (x y z w) for the keys. The bone rest positions
  repeat in this block, so the file also holds a full copy of the skeleton's positions.
* Not worked out: exactly which bones get a key in which frame, the time of each key, and how the two
  tables map a bone to its position/rotation key. These must be understood before animations can be
  written, and need a few more test files (change one number, see what moves in the game).

## What this means for the goals

* The rider is a normal 31 bone human. Where the hands, feet and body sit while riding is not in any
  vehicle file (see vehicle-format.md "Rider points"); it is a pose in these animations plus code that
  fits the hands to the handlebars (it reads `lhandlecentre` and `handlebarscentre`, vehicle struct
  offsets 0xC0..0xC8) and probably the feet to the bike.
* Custom tricks need three things: a rider animation (and a bike one), a registration in the trick
  lists (`Setup\*.xml`, the trick names in the strings, the trick book pictures) and a way to trigger it. The
  files are easy to add as loose files; the registration has not been looked at.
* Next steps: (1) finish the .cuban format by editing one animation and watching the game (the menu
  screen animations in `selection_screen` are the easiest to see), (2) find the riding pose and the code
  that places hands and feet, (3) a pose editor in the Studio.

## .cuban, corrected (tested in the game)

The header is 44 bytes: magic (12), a stamp, 31 (bones), N (keys), a flag (0 or 1), 8, 8 or 16, **A** (number of
position vectors) and **B** (number of rotations). Then A vectors of 3 floats, B quaternions (x y z w) of 4 floats,
then small byte tables. (An earlier note started the floats 4 bytes too late.) In `sit_up`, A = 32, B = 41: palette
entry 0 and 1 are the root's two key positions and entry k+1 is the rest position of bone k; the quaternion palette
holds the rotations the keys use, and entry 6 is the identity. The tables (63 bytes per row, two rows for flag 0,
three for flag 1) pick which palette entries each bone uses in each key; they are not worked out.

Test: every rotation in the 13 `selection_screen` animations was turned by 30 degrees about z and shipped as loose
files in `mods\files\Animations\selection_screen\`. The rider select screen then showed the rider twisted upside
down. So loose animation files are loaded and the quaternion palette is the pose data. `tools/anim.py`
(`read_cuban` / `write_cuban`) reads and rewrites the palettes without touching the tables, which is enough to
re-pose an existing animation. Writing a new animation with a different number of keys needs the tables.

## .cuban tables, solved (tested in the game)

After the palettes come two index tables: positions, then rotations. Each has one entry per bone and key,
ordered bone by bone (bone 0's keys, then bone 1's, ...). Keys per bone = N, or N + 1 when the flag is set (the
extra key looks like a rest/base entry). An entry is a palette number, 1, 2 or 4 bytes wide as the header says
(the two widths after the flag: 8, 16 or 32 bits). The game goes on to the second table after a multiple of 4
**entries** of the first (0xF1D5C); the second is not padded. (The three medal celebrations have 16-bit tables and lack that padding: the
game itself reads their rotations two entries off.) Checked against the sizes of all 132 files: every one parses and rebuilds to an
equal pose. The game's loader is at 0xF1C10 (header fields at +0x10 bones, +0x14 keys, +0x18 flag, +0x1C and
+0x20 index widths, +0x24 and +0x28 palette sizes, palettes from +0x2C).

`tools/anim.py`: `read_pose(data)` gives positions[bone][key] and quaternions[bone][key]; `build_cuban(pose)`
writes a complete file (palettes without repeats, index width chosen from their size). A file does not need to
match any original: a new animation can have any number of keys.

Test: bone 16 (the rider's right upper arm) turned 100 degrees about z in every key of the 13 `selection_screen`
animations and rebuilt with `build_cuban`: the Rider Select screen showed the rider with the arm raised.
Bones: see the tree above; arms run along x (right arm +x), a rotation about z lifts an arm.
Not yet known: key timing (how N keys are spread over the animation's time), the root bone's meaning of
position, and which file the game plays for riding.

## Correction for flag = 1 files, and the riding pose (tested)

With the flag set, the index tables hold bone-by-bone entries for the N keys (N x 31), then **one more entry per
bone** (31) for the extra key, not N+1 per bone. `read_pose` / `build_cuban` now do this (all 132 files still
round-trip). In the lean animations (`Generic\leen_forward`, `leen_back`; N = 2, flag = 1) key 0 is the identity
and key 1 is the lean, and the extra key (the same in both files) is a seated pose close to `sit_up`.

Finding the riding pose: turning the head (bone 4) and spine (bone 1) in the animation files and racing:

* edits to the `Stunts`, `Crashes`, `Celebrations` and `Defeats` sets alone were not needed to change the rider on
  the bike; editing only `Generic` changed it; editing only `sit_up` did not; editing only `leen_forward` and
  `leen_back` did. The race rider leaned forward with head down after a 22 degree turn of bones 1 and 4 in keys
  0 and 1 of those two files (every rider, including the computer ones).
* Turning an arm (bone 16) did nothing in the race: the hands are fitted to the handlebars by code, so arm and
  probably leg poses while riding are overridden. Body, spine and head are the animation's.
* Editing only the extra key of the lean files changed nothing visible in the frame checked.
* These files are shared by every vehicle and rider, so this changes everyone's riding posture; a per-vehicle
  pose needs a code change (which animation the rider plays is chosen in code).

## The animation list inside the game (default.xbe)

The game does not scan the Animations folder: it has a fixed table of 59 entries in `default.xbe` (file offset
0x1BB9C4, memory address 0x1CCC04), 60 bytes each: a 56-byte path without extension (`Animations\Generic\leen_back`)
and a 4-byte animation id. The loader (0xF1FD0) adds `.cuban` (or `.bas`-style names for the `_bike` files),
loads each into a 0x2C-byte slot and counts the successes. Ids seen: sit_up 17, look_round 18,
**(these are one too high: the number comes before its path in the table; the right ones are under "How the game plays them")**
look_left_right 19, look_at_grip 20, stretch_back 21, stretch_one_leg 0, lean_side_right 1, turn_right1 2,
leen_back 3, leen_forward 4, Look_back_right 5, butt_swing_short 6, Hit_from_back 7, Hit_from_right 8, landing 9,
shake_fist 10 ... short_wave 14, trick_salute 15, Kick 46, celebrations 45 to 48, defeats 49 to 51, stunts 52 to 78
(`Y` 95, `log_run_bike` 96, `bike_spin_bike` 97).

Consequence for mods: a new animation file is only played if it replaces one of these 59 names (the loose files
do this). A new trick or pose with a new name needs the table and the code that picks ids changed, which means a
patch to the recompiled game, not just data files. Ids 3 and 4 (the lean pair) are what the riding code blends
between, which is why they carry the riding posture.
Still unfound: the code that fits hands to the handlebars and feet to the pegs.

Correction: the vehicle struct fields +0xC0..0xC8 (stored near 0xA4F39) are used at 0xA6880 as one axis of the
vehicle's orientation frame (cross products, normalised), so they are not a hand offset as first guessed. The
hands/feet fitting has not been found; it is probably in the rider's own skeleton code, not in the vehicle.

## Whole body follows the riding animation (tested, corrects the earlier arm result)

Bones 23, 24, 27, 28 (thighs and shins) turned 70 degrees about x in `leen_forward`, `leen_back` and `sit_up`
changed the rider's legs in the race. Bones 7, 8, 9, 10 (left arm) and 15, 16, 17 (right arm) turned 80 degrees
about x lifted both hands off the handlebars into the air, while the bike was driven normally. So arms and legs
are NOT fitted by code: the riding pose is entirely these animation files, and the earlier no-change arm test
simply turned a single bone about an axis that hid the effect. No hand/foot placement code needs to be found.

Consequence: a seated cart rider is a data-only job: write new poses for `leen_back` / `leen_forward` / `sit_up`
(three files, N = 2 keys, the lean pair blend between them) with the legs and arms where they should be.
Remaining work is a pose editor in the Vehicle Studio, and per-vehicle poses (the files are shared by all
vehicles, so one vehicle's seating would change every vehicle unless the animation choice is patched).

## Rider pose page in the Vehicle Studio

`Rider pose` (left menu) edits the three riding files (`sit_up`, `leen_back`, `leen_forward`): a stick-figure
preview (side or front), the bone list, and X/Y/Z sliders that turn the chosen bone on top of the game's pose, for
one key or all keys. Save writes loose `Animations\Generic\*.cuban` (via `anim.build_cuban`); "Back to the game's
poses" removes them. Server: GET/POST `/api/pose`. Tested: arms raised from the page showed in a race. Not yet:
per-vehicle poses, and poses for the trick animations.

## Per-vehicle poses (built, tested on Linux)

The animation set is loaded by `sub_000F2190` -> `sub_000F1FD0` (the 59-entry table) from the race loader
`sub_00065140`, and is one global table shared by every rider. So a vehicle's own pose applies to the whole race
(the player's vehicle decides; opponents copy it).

* **Where the choice lives.** The racers do not exist yet when the animations load (a scan for them found none).
  The player's race setup object is at global `0x1D8634`; its `+0x38` is the chosen vehicle's index (the same
  field `sub_00025FA0` multiplies by `0x478`). Index into the vehicle array (`0x1DA128`, records of `0x478`
  bytes, name pointer at `+0x1C`). Found by dumping guest RAM at the animation load for three different choices and
  comparing (index 0, 2, 1).
* **The hook.** `src/decomp/vehicle_pose.c` registers a resolver with the file overlay
  (`xbox_set_vehicle_resolver`, in `patches/xboxrecomp-file-overlay.patch`, Windows and POSIX variants). When the
  game opens `Animations\Generic\<file>`, the overlay first tries
  `<overlay folder>/Animations/Vehicle/<Vehicle>/Generic/<file>`, then the usual shared file.
* **Test.** A Bandit-only copy of the three riding files with the arms turned 80 degrees: choosing Bandit showed
  the arms raised in the race and the overlay served all three files; choosing Charger served none and the
  rider sat normally.
* **Studio.** The Rider pose page has a selector (every vehicle, or one vehicle). Saving for one vehicle writes
  `mods/files/Animations/Vehicle/<Name>/Generic/<file>.cuban`; a pose equal to the shared one is not kept.
* Not done: per-opponent poses (needs the riding code changed), the Windows build of the patch (the code mirrors
  the POSIX one but has not been compiled).

## The lean files are changes on top of the sitting pose (preview, partly tested)

Read as full poses, the lean files give a nonsense skeleton (arms out sideways, legs crossed, body upright), while the
sitting pose reads fine. Their non-root bone offsets are small numbers, not the skeleton's own offsets (sitting up
matches `MALE1.bas` exactly), and key 1 holds small turns. Race tests with turns of bone 1 in only key 0 or only key 1
of both lean files each changed the rider's lean, so both keys are used by the game (the extra key is not).
The Rider pose page now draws a lean key as the sitting pose's key 0 turned by the lean key
(`sit_up[b][0] * lean[b][k]`), with the skeleton's own bone offsets; this gives a seated, forward-leaning rider with
arms to the bars. Not proven against the game's own blend; the order of the two turns was not tested.

## 3D rider on the vehicle (Rider pose page)

The page draws the skeleton as plain boxes (no rider mesh: the rider `.rom` is a skinned format that is not decoded)
on the vehicle's 3D view. The pelvis sits on the vehicle's `saddlecentre` point plus the pose's root offset, with two
sliders (up, forward) to nudge it. Orange marks show the handlebar grip and foot peg points so you can see whether the
pose reaches them. It follows every slider and the lean loop. Where the game really puts the rider is not known, so
the placement is a guess that looked right from the side on the ATC.

## Animation update manager and distance detail (traced 2026-12-10)

The game animates racers through `cAnimUpdateManager`, one global object at `0x001D7528` (strings "Can't register
object with cAnimUpdateManager" at the register function). Addresses are Xbox virtual addresses.

| Address | What |
|---|---|
| `0x00072080` | reset: 8 slots of 0x18 bytes from manager+4, each with object, near², far², nearest player distance², rate, flags |
| `0x00071E50` | register(object, near, far) -> slot (8 slots; called with FLT_MAX twice for every character, so unlimited) |
| `0x00071ED0` | set a slot's near and far (squares them). Racers get **50 m and 100 m** (`0x000290A0`) |
| `0x00071F10` | set list size and budget. List 0 gets 1 and **7.0** (`0x00028D40`, value at `0x001AEF44`) |
| `0x00071F50` | mark a slot as a player (flag bit 0): distances are measured to the nearest player |
| `0x00072450` | update, once a frame (called at `0x0009F91D`): nearest-player distance² per slot; rate 1.0 if within near, 0.5 up to far, 0 beyond; then, if the rates of the listed racers add to more than the budget, the farthest are stepped down by 0.5 until it fits; then `0x00020970(mode)` per object: 0 full, 1 half, 3 none |
| `0x000209B0` | `cObjectCharacter::QueryAnimUpdate(dt)`: adds dt to a time store (+0x50; not added in mode 3), then by mode (+0x4C): 0 updates every call; 1 and 2 every other call (+0x58 toggles each call); 3 not at all. An update advances the skeleton by the stored time (`0x000EBA30`) and clears the store. Mode 2 turns into 3 when the animation ends |

So the "choppier with distance" is deliberate: every other frame (time-correct, since the store adds up) from 50 to
100 m, frozen beyond 100 m, and with all eight racers at full rate (cost 8 against the budget 7) the two farthest
are at half rate even when close. Updates are counted per call, so at a higher frame rate than the 60 steps a second
they would run at the call rate.

`QPR2_ANIM_DETAIL` (an environment variable; its launcher setting was removed on 2026-12-11 because no difference could be seen) stretches near, far and the budget by
1 to 20, or 0 for every racer every frame at any distance. Done by `decomp_00071ED0` / `decomp_00071F10`.
Not yet checked: what happens to a frozen racer's pose when it unfreezes, and the other callers of
`QueryAnimUpdate` (crashes, stunts).

### Measured in a race (2026-12-10, `QPR2_ANIM_LOG=1`)

* Every racer's position changes on every one of 600 game frames, whatever its animation rate: movement is not thinned
  out with distance.
* Original rates: only the player is at full rate. The others are at rate 1 (every other frame) or 3 (none),
  and not only far ones: racers 35-50 m away were frozen a third of the time, because of the group budget
  (7.0 against 8 racers at 1.0 each). `QPR2_ANIM_DETAIL=0` gives all racers rate 0 at all times.
* `QPR2_SMOOTH_LOG=3` (frame smoothing above 60 fps) shows objects paired with the frame before at every distance
  (about 96%, the rest "alone"), none treated as jumped. So the smoothing is not what makes far racers choppy.

`0x000EBA30` (skeleton advance by dt, hooked as Skeleton_Advance; `QPR2_ANIM_LOG=1` prints steps per skeleton):
in a race every skeleton it sees is stepped about 60 times a second with dt 1/60, in both "Original" and "Everyone"
rider animation distance. So the rider-rate gating is not applied here; the function that actually poses far riders
is still to be found (the rider's pose is probably built by a different update, called from `0x2F3A0`).

`0x000209B0` (rider animation update, hooked as Character_QueryAnimUpdate, `QPR2_ANIM_CATCHUP=0` restores the original):
the original stores the latest dt (not a sum) in +0x50 while the rider is at rate 3 ("none"), so the time of skipped
frames is lost and a rider that is stepped now and then plays slower than real time (measured: far racers advanced
about 60% of the player's animation time over the same stretch). The hook sums the time (capped at 0.25 s) instead.
Rates 0 and 1 already summed. Ring order of the skeleton step: `+0x50` time, `+0x60`, `+0x5C` handed to 0xEBA30.
Riders still hold completely still while at rate 3.

### Skeleton words that change (QPR2_ANIM_FIELDS=1, with QPR2_ANIM_LOG=1)

For an AI racer's skeleton (race, blend-test track) the words that change often are floats at +0x54, +0x58, +0x7C,
+0x80, +0xA4, +0xA8, +0xCC, +0xD0 (pairs: a time and a weight, about 0x28 bytes apart), while +0x38, +0x60, +0x88,
+0xB0, +0xD8 hold few-times-changing words of the form 0x126xxxx / 0x124xxxx (probably an animation reference),
+0x34 0xFFFF. So the skeleton holds a short table of animation channels (reference, time, weight). The player's
skeleton barely changes in the same window (only +0xC8, counting). Which channel is a trick, and how the table is
filled when a trick starts, is not yet traced: that needs a race with a jump and trick (the harness does not do one).

## Any animation in the Rider pose page (December 2026, preview tested; saving not yet tried in a race)

The page's "Other animations" list holds every game animation that moves the rider's 31 bones (126: Generic, Stunts,
Crashes, Celebrations, Defeats, selection screen; the one-bone `*_bike` files are left out). Pick one, scrub or play its
keys (about 30 a second), turn bones as for the riding poses, Save. A changed animation is written as a loose
`Animations\<Set>\<name>.cuban` and applies to every vehicle (only the three riding files can differ per vehicle:
the vehicle resolver only looks in `Animations\Generic`). "Back to the game's version of this animation" removes it.
Server: `GET /api/anims`, `GET /api/pose?file=Set/name`, `POST /api/pose {reset:true,file}`. Not yet known: whether the
stunt keys are full poses (the preview treats them so; the lean files are changes on top of the sitting pose) and
the time between keys. Keys can be turned but not added or removed.

## Lean files are additive on their own base key (preview corrected, December 2026)

Per bone, a lean file (`leen_back`, `leen_forward`, flag 1) has keys 0 and 1 plus a last "base" key. Key 0 is the
identity rotation and a zero position for every bone (no change); key 1 holds a small change (the root's position
change is e.g. 0, -0.05, -0.40); the base key is a full riding pose (rest positions, the arms to the bars) and is the
same in both files. Trying the ways to combine them, only `R = parent * key * base` (positions: base + key; the
root: the sitting pose's root + key) keeps the hands one bar-width apart (0.58 to 0.65 m) in key 0 and 1 of both files;
the earlier guess `sit_up * key` flung the arms out (1.0 to 1.7 m apart). The Rider pose page uses the new rule. Other
animations (flag 0) are full poses and start with the hands 0.59 m apart, so they are drawn as stored. Not proven
against the game's own blend; the shoulder helper bones 13, 14, 21, 22 (a second chain below each shoulder, 0.04 to
0.07 m long) are drawn thin and dashed and left out of the 3D rider. Keys of full-pose animations can now be inserted
and deleted (the file is rebuilt with the new count).

## Every animation can be per vehicle (December 2026; the editor side tested, the game side compiled only)

The file overlay now looks for `Animations/Vehicle/<Vehicle>/<Set>/<file>.cuban` before `Animations/<Set>/<file>.cuban`
for every set (Generic, Stunts, Crashes, Celebrations, Defeats, selection_screen, and the one-bone `*_bike` files),
not just the three riding poses (`patches/xboxrecomp-file-overlay.patch`, Windows and POSIX variants; the POSIX
variant was syntax-checked, neither has been run in a race). The player's vehicle decides for the whole race, as before:
opponents play the player's vehicle's animations. The Vehicle Studio's scope selector ("Every vehicle" or one vehicle)
now applies to any animation: saving with a vehicle chosen writes the vehicle's own copy and leaves every other vehicle
alone; the picker marks "<Vehicle>'s own" and "changed for all". A copy equal to what the other vehicles use is not kept.
`GET /api/anims?vehicle=` lists the animations with an `own` flag; `GET/POST /api/pose` take the vehicle for any animation.

## Where the rider sits (December 2026, found by fitting; preview only)

The game ignores the saddle point, so the preview's earlier "saddle point plus nothing" put the rider about 0.25 m too low,
inside the vehicle. Fitting the sitting pose (`sit_up` key 0) to the grip and peg points of the original vehicles (all 11 have
identical points) gives a skeleton origin at (0, 1.034, -0.357) in the vehicle's own space: the hands then land within 6 cm
of the grips, the ankles 6 to 8 cm above the pegs and the toes about 0.2 m past them, and the pelvis 12 cm above the saddle
point. The Studio uses that origin (`RIDER_ANCHOR`), also when the vehicle's points are changed: the rider does not follow them.
"Fit rider to vehicle" moves the rider up and forward so that hands and ankles meet the vehicle's current points as in the
game's own setup (it reads 0 for an unchanged vehicle) and reports how far off the hands and feet still are; "Apply in the
game" turns that into Move rider. The anchor is inferred, not read from the game's code.

## Every file with the flag is additive, not only the lean pair (December 2026)

Checked on all 62 + 24 + 13 files: every animation with flag 1 (16 in Generic: Kick, turn_right1, Hit_from_back,
landing, shake_fist, ...; 13 in Crashes) has the identity rotation and a zero position for every bone in key 0, and a
full riding pose in its last key. Drawn as stored, key 0 put the ankles 0.28 m and the hands 0.47 m below the base
pose (hands under the bars, feet under the pegs). They are changes on top of the last key like the lean files:
`R = parent * key * base`, position = base + key, **and the root too** (base root + key; the earlier rule used the
sitting pose's root, which is 0.13 m lower than the base pose's). With that, key 0 of every flag-1 file equals the base
pose and the ankles stay at the pegs (-0.64 m in the skeleton's frame) in all keys. The server now sends `flag` per file.

## Which riding keys the game uses (December 2026, tested in races)

Of the three riding files only keys 1 and 2 of `leen_back` and `leen_forward` show in a race. Key 1 is the seat and is the same in both files; key 2 is
the full lean. Their last key and `sit_up` changed nothing we could see. So the Studio's Rider pose page (`tools/posing.js`) has three poses, Sitting,
Leaning back and Leaning forward, and keeps the seat the same in both files. Hands and feet stay where they are put; the arms and legs are worked out.

A vehicle's own animations (`Animations/Vehicle/<Vehicle>/...`) used to be ignored for added vehicles: `vehicle_pose.c` stopped at the game's eleven.
It now takes the count from the game's name table, which holds the added ones too.

## How the game plays them (traced and tested in races, December 2026)

**Numbers.** lean_side_right 0, turn_right1 1, leen_back 2, leen_forward 3, landing 4, Kick 5, Hit_from_back 6, Hit_from_right 7,
Look_back_right 8, fidgets 9 to 21, crashes 22 to 44, celebrations 45 to 47, defeats 48 to 50, tricks 51 to 78, rider select screen from 79,
log_run_bike 95, bike_spin_bike 96, clicker_bike 97. The database is the global 0x1D3ED0 (count, slots of 0x2C bytes), 98 slots, freed and
cleared after a race. A clip holds its number in a signed byte, so 98 to 127 are free for ours.

**Speed.** A key lasts 0.05 s, times the trick's `mTrickSpeedFactor` (mostly 0.56). The mixer goes smoothly from key to key.

**Riding** (0x29DB0, every frame) is a sum of changes on the base pose, each scrubbed by how far: steering (1, mirrored for left), lean back
(2) or forward (3), lean to a side (0), landing (4). There is no animation for a wheelie, two wheels or a jump without a trick.

**Tricks** are 28 records of 0x30 bytes at the trick object (0x1D8930) + 4, from `Setup\Tricks.xml`: level, buttons (+4, how a trick is
found, so they have to differ), points (+8), points for holding (+A), rider clip (+18), clip for the way back (+1C), vehicle clip (+20, -1
none), keys left out at the start, the end, while held and on the way back (+24 to +27), speed (+28), flags (+2C). The times in the XML are not
used: 0x72F70 works them out each race. A trick (0x2B1D0) blends into its first key (0.07 s), plays up to its last keys, goes back and forth over
the `+26` last ones while the button is down, then plays backward to the seat. Flags: 1 once, with no way back; 2 the way back mirrored;
4 mirrored by chance; 8 always mirrored; 0x10 no holding; 0x20 the vehicle's clip on the way back too; 0x40 the way back plays forward; 0x80
no back and forth. The vehicle's clip has one bone, turned about the vehicle's own origin.

## Your own animations (the Studio's Animations page)

`tools/moves.js` (the page), `tools/moves.py` (poses to files), `src/decomp/moves_ext.c` (the game). An animation is a few poses with times;
the poses stay in `moves.json` and every file is made again from them. All of it is in `Animations\`, or in
`Animations\Vehicle\<Vehicle>\` for one vehicle:

| File | What |
|---|---|
| `Riding\<situation>.cuban` | wheelie, two_wheels, two_wheels_right, nose, air, boost, still: whole poses (flag 0), 20 keys a second, round and round |
| `Stunts\<file>.cuban` | a trick in place of the game's, 40 keys a second |
| `Stunts\<trick>_vehicle.cuban` | how the vehicle moves in it: one bone |
| `tricks.txt` | one line a trick: `Superman speed=0.5 flags=0 loop=0 loopexit=0 points=1500 hold=100 level=1 bike=1 title=Name` |

**Riding moves.** The four wheels' contacts (as the game's own wheelie counter reads them) tell the situation, and
the tilt from the ground the vehicle last stood on has to agree (6 degrees): on rough ground two wheels leave it all the time. After the game's own layers one
more is added: slot 98 + the rider's number, whose second key is written anew each step with the change from sitting to the wanted pose. The
leans fade out meanwhile; steering stays. `two_wheels_right` without a file is `two_wheels` mirrored. Computer riders do them too, with
their own vehicle's files.

**Tricks.** `tricks.txt` is read at 0x72F70 over the game's records, which are put back first, so nothing is left of the last race's. Slots 106
to 127 hold the vehicles' movements (22 at most). A name of your own is a new text in the game's table. The tricks' files are the ones of the
player's vehicle, for every rider in the race. The Trick Book in the menus shows the game's own animation (its files are the `_TB` ones).

**Trying it.** `QPR2_MOVE_SHOW=wheelie` (any situation) keeps the riders in it; `=trick:Superman` makes the player's vehicle jump by itself every few
seconds and do the trick.
`QPR2_MOVE_LOG=1` prints each situation as it begins, with the tilt.
