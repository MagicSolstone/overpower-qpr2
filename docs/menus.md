# The game's menus: first map (2026-12-09)

Goal: put our own options pages inside the game's menus, so they look native and
follow whatever controller is in use. This is the first pass: what the menu
system is made of and where to cut in. Addresses are in the original program
(`default.xbe`), as the recomp names them. Nothing here is game data; the page
names and numbers were read from the program and the unpacked disc.

## What is in the game's files

- `ATV\Setup\Frontend.xml` gives each screen only a title string, a watermark
  string and a background picture (`back_A` to `back_K`). It holds **no layout**:
  where buttons and text go is in the program.
- `ATV\Strings\Strings_USA.txt` (and the other languages) holds the text. A new
  line of text means a new string key, which the file overlay can add.
- `ATV\FrontEnd\*.bed` describe pictures cut from a `.bog` image (name, position,
  size). They include **`Buttons_Xbox`, `Buttons_PS2` and `Buttons_GC`**, and big
  pad overlays for the same three. The game already has PlayStation and
  GameCube button pictures; it picks them by controller type. That answers the
  "native-looking buttons for any pad" question without making new art.
- `ATV\Fonts\*.bed` describe the four bitmap fonts (`Font32`, `Mgramme*`), one
  record per character.

## How a page is made

Every menu page is an object of a class chosen by number:

- `0x00037010` is the page factory; `0x00037920` is a tail jump to it. Its
  arguments are the page number, the page name text (`ID_...`) and a third value.
- It looks the number up in a 64-byte table at `0x000376FC` (page number to
  class), then allocates an object of that class's size and runs that class's
  constructor with the object, the page number, the name and the third value.
- There are 34 such classes (constructors at `0x00036040` to `0x00036C30`,
  `0x0003A760`, `0x0003DC10`, `0x0003E260`, `0x0005FAF0` and `0x0005FB30`), and
  three more classes (34 to 36, for pages `0x3C`, `0x3E` and `0x3F`) whose
  code the factory reaches a different way. Page numbers with class 37 make
  nothing.
  (Which page number is which class is in `docs/rider-format.md` and `docs/vehicle-format.md`: pages 2, 5, 9, 0x18,
  0x1F, 0x21, 0x24 and 0x29 are the Rider Select class `0x5FAF0`; this list's pairing of numbers to classes elsewhere is not to be trusted.)
- The page name text is what `custom_tracks.c` already watches
  (`ID_TRACK_SELECT_PAGE`), through a hook on the factory.

Page numbers found so far (class number from the table; classes shared between
pages are the same screen type with different content):

| Page | Name | Class | Constructor | Object size |
|---|---|---|---|---|
| 0x0A | ID_ATVSELECTPAGE (arcade) | 3 | 0x00036110 | 0x348 |
| 0x0B | ID_ARCSTATUSPAGE | 6 | 0x000362E0 | 0x1B8 |
| 0x0D | ID_NEWGAMEPAGE | 8 | 0x000362B0 | 0x140 |
| 0x0E | ID_NEWCHAMPSELECT | 9 | 0x00036170 | 0x164 |
| 0x14 | ID_CHAMP_COMPLETE_PAGE | 12 | 0x00036730 | 0x214 |
| 0x16 | ID_CC_TRACKS_PAGE | 13 | 0x00036760 | 0x20C |
| 0x17 | ID_CC_POINTS_DIST_PAGE | 14 | 0x00036220 | 0x144 |
| 0x19, 0x28 | ID_ATV_SELECT | 3 | 0x00036110 | 0x348 |
| 0x1A | ID_RIDER_PROG | 15 | 0x00036C30 | 0x140 |
| 0x1B | ID_MULTIPLAYER_MODE_PAGE | 16 | 0x0003A760 | 0x738 |
| 0x25 | ID_MULTI_PAGE | 18 | 0x0003DC10 | 0x680 |
| 0x29 | ID_RIDER_SELECT_PAGE | 2 | 0x000360B0 | 0x238 |
| 0x2A | ID_FREESTYLE_CH_SELECT | 20 | 0x00036040 | 0x490 |
| 0x2D | ID_TRICK_BOOK_PAGE | 21 | 0x00036080 | 0x248 |
| 0x2E | ID_PROFILE_SELECTION_PAGE | 22 | 0x00036450 | 0x54C |
| 0x2F | ID_CREATEPROFILE_PAGE | 23 | 0x00036490 | 0x208 |
| 0x30 | ID_NAMEPROFILE_PAGE | 24 | 0x000364F0 | 0x8D8 |
| **0x31** | **ID_OPTIONSPAGE** | 25 | 0x00036520 | 0x25C |
| 0x36 | ID_OPTIONS_CONTROLLER | 30 | 0x00036610 | 0x140 |
| 0x37 | ID_OPTIONS_ACCLAIM_EXTRAS | 31 | 0x00036640 | 0x140 |
| 0x39 | ID_LANGUAGE_SELECT | 33 | 0x0005FB30 | 0x66C |

Page numbers `0x32` to `0x35` map to classes 26 to 29 (constructors
`0x00036550`, `0x00036580`, `0x000365B0`, `0x000365E0`; sizes 0x140, 0x140,
0x180, 0x140). Those are very likely the options sub-pages (audio, camera and
the others), created from `ID_OPTIONS_SUBPAGE`; **not yet confirmed**.

## The options screens that exist

`Options` (the list), `Options_Sound`, `Options_Camera`, `Options_Controller`
(and a sub-menu), `Options_Language`, `Options_Replays`, `Options_Credits`,
`Options_Acclaim_Extras`, `Playlist` (music) and `TV_Settings`. Pieces named in
the program: `ID_OPTIONSPAGE`, `ID_OPTIONS_SUBPAGE`, `ID_OPTIONS_AUDIO`,
`ID_SOUND_MINIPAGE`, `ID_SOUNDCONTROL_BTN`, `ID_CAMERA_MINIPAGE`,
`ID_CONTROLLER_MINIPAGE`, `ID_MUSIC`, `ID_STRING_MUSIC_TRACK`, and in the race
pause menu `ID_RACEMENU_SOUND`, `ID_RACEMENU_CAMERA`, `ID_RACEMENU_CONTROL`.
There is no graphics page; that is the page we would add.

## What this suggests

1. **A new "Graphics" page is a copy of an existing sub-page**, for example the
   audio one: a new page number, a class entry (reusing that class's
   constructor), a line in the options list, and string keys added through the
   overlay. Its sliders would call our code (resolution, frame rate, view
   distance) instead of the game's sound settings.
2. **The game's own sound page** can keep its sliders and be pointed at our
   mixer's levels; the reverb choice becomes one more slider.
3. **Controller pictures** need no new art: use the existing `Buttons_PS2` and
   `Buttons_GC` sets, chosen by the pad in use.
4. The page factory is small and already hooked; extending its table is the
   likely cut-in point.

## Second pass (2026-12-09): a contradiction to settle

Each page class is a small constructor: it calls a shared base constructor
(`0x0004FAD0`, with a kind number and the page name), stores the class's
**vtable** (`0x001B0F70` upward, 0x80 apart) and calls a **per-page init
function** that builds the buttons, bars and text as child objects
(`0x0010FAA0` adds a child). The vtable holds the page's behaviour (draw,
input); the init holds its layout, in numbers inside the code.

The table above does not hold up in one place. The constructor I matched to
`ID_OPTIONSPAGE` (`0x00036520`, init `0x0004AC20`) builds a **points table**
(`ID_POINTSHBAR`, `ID_HEADINGS`, `ID_POSITIONS`, `ID_POINTS`) and passes the
literal `0x17` to the base constructor, which is the number of
`ID_CC_POINTS_DIST_PAGE`. So either the factory's switch is listed in a
different order than its table, or the number I read as a page number is not
one. The page-number to class lookup (byte table at `0x000376FC`) is real, but
the **class to constructor step cannot be trusted until it is checked at run
time**. Treat the constructor column above as unverified.

How to settle it: add entry hooks for the 34 constructors (the lifter reads them
from `src/render/d3d_hooks.c`, as it does for the factory), play through the
menus, and log page name, constructor and vtable together. That needs a
re-lift, which changes the shared build, so it is best done in a separate copy of
the recomp.

Static facts that stand regardless:

- The list that the options constructor-like pages fill is built from child
  objects with fixed positions in the code, so a page cannot gain a row by data
  alone; a new page needs its own init function, written by us in C and
  called from a copy of a constructor.
- The game owns three button sets (Xbox, PlayStation, GameCube) and four
  bitmap fonts, all addressable through the `.bed` files.
- Input already reaches us as an Xbox pad report whatever device is used
  (keyboard included), through the filter in `custom_tracks.c`. A menu page of
  ours, or the overlay, therefore follows any input device with no extra work.

## Run-time check (2026-12-09)

Done in a separate copy of the recomp (`qpr2-menu-probe`, outside the repository)
with a hook on every page constructor and a log line in the factory. The game
was driven through the menus. Pairs seen, page number to the constructor that
actually ran:

| Page | Name | Constructor |
|---|---|---|
| 0x01 | ID_MAINMENUPAGE | 0x000366A0 |
| 0x2E | ID_PROFILE_SELECTION_PAGE | 0x000363D0 |
| 0x2F | ID_CREATEPROFILE_PAGE | 0x000362E0 |
| 0x30 | ID_NAMEPROFILE_PAGE | 0x00036370 |
| **0x31** | **ID_OPTIONSPAGE (the options list)** | **0x000362B0** |
| 0x32 | ID_OPTIONS_SUBPAGE (first entry) | 0x00036170 |
| 0x34 | ID_OPTIONS_SUBPAGE (third entry) | 0x000361B0 |
| 0x35 | ID_OPTIONS_SUBPAGE (second entry) | 0x00036730 |

What this settles:

- Every table above that gave a constructor from the byte table at `0x000376FC`
  was wrong: the real constructor is not the one that table and the factory's
  listed order suggest, so **the earlier constructor column is replaced by this
  one and must not be used**. The page-number and name pairs in the earlier
  table are still correct (they come from the callers).
- The options list is built by `0x000362B0`, the sub-pages by `0x00036170`,
  `0x00036730` and `0x000361B0`. Their constructors take the name and the
  page number as their two arguments, the other way round from the first
  group.
- The factory is called once per page opened, so a page has no state before it
  is made; going back to the list makes a new list page each time.
- Which of the three sub-pages is Audio is not yet known: the pictures taken
  of the screen showed another window, so the order of the entries could not
  be read. The first, second and third entries are most likely Audio, Camera
  and Controller, as in the game's string file, but that is a guess.

The probe copy is a few hundred megabytes and can be deleted when it is not
needed; the hooks live only there.

## How the options screens work (2026-12-09, read from the code)

Checked against the run-time log above.

**The list** (`0x000362B0`, init `0x00055AD0`, 690 bytes, short enough to
rewrite). For each of six buttons it allocates a 0x7C-byte widget, looks up the
label with `0x000E0830(strings, id)`, builds the button with `0x00035E90`
(rectangle, button name, label), adds it to the page with `0x0010FAA0` and moves
down by a fixed step. The six, in order, with string numbers:

| Button name | Label string | Opens page |
|---|---|---|
| ID_OPTIONS_AUDIO | 0x1F "Audio" | 0x32 |
| ID_OPTIONS_CONTROLLER | 0xA2 "Controller" | 0x35 |
| ID_OPTIONS_CAMERA | 0x4B "Camera" | 0x34 |
| ID_OPTIONS_PROFILES | 0x2C2 "Profiles" | 0x2E |
| ID_OPTIONS_ACCLAIM_EXTRAS | 0x02 "Acclaim Extras" | 0x37 |
| ID_OPTIONS_CREDITS | 0xB2 "Credits" | (a separate state) |

String numbers are line numbers (counting from 0) in
`ATV\Strings\Strings_<LANG>.txt`, six files, one per language. The page list
confirms that the audio page is 0x32, with controller 0x35 and camera 0x34.

**Choosing a button** (`0x000BA860`, 544 bytes): compares the pressed button's
name with each of those names and, on a match, makes a small transition object
(`0x000BA050` takes the page number) and hands it to the page stack
(`0x000BCA10`). The object, when it runs (`0x000BA1C0`), makes the page with the
page factory and pushes it. Going back runs `0x000BA130`, which makes a fresh
options list.

**The audio page** (class with constructor `0x00036170`, init `0x00055D90`):
builds a row of slider widgets (picture `FrontEnd\Soundbar`, `BAR_OFF` and
`BAR_ON`) whose values it reads from game settings, then the button rows
(`ID_SOUNDCONTROL_BTN`, `ID_PLAYLIST_BTN`) and a Back button. Slider labels come
from a table of string numbers at `0x001CA288`.

### What adding a "Graphics" entry takes

1. Text: append lines to the six string files with the overlay (the game reads
   strings by line number, so new lines at the end do not shift anything).
2. The list: a new C version of the list builder (`0x00055AD0`) that makes
   seven buttons instead of six, written with the game's own widget functions.
   This is a decompiled function in the project's sense, listed in
   `src/decomp/functions.def`.
3. The button handler (`0x000BA860`): a new C version that also matches the new
   button name and opens a new page number.
4. A new page: a copy of the audio constructor with its own init, in C, that
   builds sliders and buttons the same way but reads and writes **our**
   settings. Its sliders would call into the options code in
   `src/render/options_menu.c`.
5. The page factory (`0x00037010`) must send the new page number to the new
   constructor; a C version of the factory is the clean way.

Everything the page needs (widgets, fonts, slider pictures, button pictures)
already exists in the game. The pieces to learn next are the slider widget
(`0x0004D310`, how a value is stored and read back) and the text button
(`0x00054360`).

## Not yet known

- How the audio sliders store and read back their values (`0x0004D310`).
- How a page reads the pad and moves the highlight between buttons.
- How the pause menu pages are built; they look like a separate family
  (`ID_PAUSE_SUBPAGE`, `ID_RACEMENU_*`).

Next step: read the constructor of the options list (`0x00036520`) and the audio
sub-page, then a test that adds a page entry and shows a blank page.

## Measured on the running game (headless Linux)

`tools/menu_drive_linux.py ROOT options` starts the probe build on a virtual
display (Xvfb, llvmpipe Vulkan) inside WSL, presses keys with xdotool, finds the
highlighted row by colour, takes screenshots and leaves the log for reading. No
window opens on the desktop. Keys: arrows move, Z selects (A), X goes back (B);
the cursor wraps and its position is remembered between runs, so the script
looks for the orange highlight instead of counting presses.

Options list (page `0x31`), six button widgets, all vtable `0x1B0D08`, size
0.115 high; the y value at widget offset `+0x10` is:
0.3383, 0.18, 0.0217, -0.1367, -0.295, -0.4533 (step -0.1583, x = -0.425
at `+0x0C`, scale 0.85 at `+0x14`). A seventh row would sit at about
-0.6117, which on screen is a little above the bottom bar, so a Graphics entry
fits without moving the others. Screenshot of the page: six rows from AUDIO to
CREDITS with free space below.

Next: the slider widget and the highlight handling, then add the seventh row.

## The Graphics entry (built, `src/render/menu_gfx.c`)

Verified headless: a seventh button "Graphics" on the Options list, opening a
page of the game's own buttons (master / engine / effects volume, reverb, frame
rate, Back) that read and change our settings (`options_menu.c`, the same ones
as the F1 screen). A on a row steps its value, B returns to the real list.

How, with entry hooks only (no game function is replaced):
- button constructor `0x35E90`: on the real list the Credits row moves down one
  step; on our page the six option buttons get our names and labels;
- `AddChild` `0x10FAA0`: the Graphics button is made with the game's own
  constructor just before Credits goes in;
- the page is shown through the game's screen transition (`0xBA050` + `0xBCA10`).
  That page has no handler object under it (the list made from the main menu
  has `0xBA860`'s object), so presses go nowhere. The message router `0xBCBD0`
  hook sees the top of the stack is our transition object and handles the press
  itself, or hands it to `0xBA860` for the real list we rebuild on Back;
- the page factory `0x37920` hook tells our page (name ID_OPTIONS_SUBPAGE) from
  the real list (ID_OPTIONSPAGE).

Gotcha: the lifter defines `eax`, `ecx` ... as macros for `g_eax`, `g_ecx`, so a
C parameter named `ecx` silently shadows the register global.


## The F1 settings screen (2026-12-15)

`src/render/options_menu.c` is now the in-game home for the launcher's settings: five pages (Sound, Picture, Speed, Game, Controls), Up/Down to pick, Left/Right to change, Black/White (PgUp/PgDn) to turn the page, B / Esc / F1 to close. Each setting uses the launcher's own key (`launcher.json`) and starts from the value the launcher passed in the environment.

- **Live** (applied at once): the six sound levels, atmosphere, glow, colour, smoothing, sharpen and sky (`VkRenderer_SetLook`), frame rate (when smoothing is running), smooth riders (`Smooth_SetObjects`), music level (`AudioGame_SetMusicLevel`).
- **Next launch** (shown with a star): V-Sync, view distance, screen shape, texture sharpness, scaling, button pictures, keyboard, vibration, deadzone, steering, trigger, stick swap and invert. These are read once at start.
- **Keeping changes:** the launcher sets `QPR2_SETTINGS_FILE` to `launcher.json`; closing the screen rewrites just the changed keys there, and the launcher reloads them when the game exits. Without the launcher (no variable) changes last until the game closes.
- Not moved yet: renderer choice, resolution, window size, key and pad bindings, mods, tests. Those stay in the launcher.
