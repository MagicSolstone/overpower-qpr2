# Button pictures: Xbox, PlayStation, Nintendo

The game carries three sets of button art (`Buttons_`, `BigPad_`, `TrickPad_` with
`XBox`, `PS2` or `GC` in the name) and the program opens the Xbox set by name.
`QPR2_BUTTONS=playstation` or `nintendo` (launcher: Graphics > Button pictures)
makes `button_icons()` in `src/decomp/recomp_glue.c` rewrite those six names in
memory once, on the first game frame, before the pictures are opened. Each name
is checked first; one that holds something else is left alone and logged.

Checked on Linux: PlayStation shows the PlayStation SELECT / TRICK BOOK / BACK
pictures in the menus. Not done: the lesson (tutorial) texts still say Xbox button
names; the game has `_PS2` and `_GC` versions of those strings that could be used
the same way. Detecting the pad type automatically is not done.
