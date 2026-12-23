# Moving to Vulkan

**Decided 2026-12-08:** Vulkan is to be the one renderer, on Windows, Linux and
Android. Direct3D 11 stays only until Vulkan has taken over, and so does the
recomp's older renderer.

## Order of work

| # | Step | Done when |
|---|---|---|
| 1 | Shared code out of the Direct3D renderer: **done** (`src\render\draw_common.c`) | Replayed frames unchanged |
| 2 | Shaders to SPIR-V: **done** (`tools\spirv.ps1`) | Every shader of the recorded frames builds |
| 3 | A Vulkan renderer for recorded frames: **done** (`src\render\vulkan\`) | Its pictures match Direct3D's, apart from rounding |
| 4 | Vulkan in the game window: **drawing, still under test** | 120+ fps with no dips in races and split screen |
| 5 | Delete Direct3D 11, then the old renderer | Nothing draws with them |
| 6 | Native Linux: our code and patches without Windows calls | Builds and plays on Linux |
| 7 | Android: ARM64 build, touch and controllers, importing disc files | Plays on a phone |

The Direct3D 11 renderer and the old renderer are still there: the first takes
over if Vulkan will not start, or in a build made without the Vulkan SDK. Step 5
waits until Vulkan has been raced by hand.

Vulkan is only part of steps 6 and 7. The recomp already builds for Linux x86-64
(drawing in software at 1 to 2 fps); ARM64 builds too since 2026-12-17 ([arm64.md](arm64.md)).

## Native Linux (2026-12-08)

The game builds on Ubuntu 24.04 with our Vulkan renderer in an SDL window, and
was driven from the intro movie through the menus into the first lesson, seen in
screenshots. This was Ubuntu under Windows (WSL) on a virtual display, with
Vulkan done by the processor (llvmpipe): 60 fps there, which says nothing about
a real graphics card.

- Off Windows, `renderer.c` and `world_layer.c` (Direct3D) are not built, and
  Vulkan is required.
- `RECOMP_EXT_VMA=1` is needed, or the game's memory collides with the system's
  libraries and it crashes at start.
- Translate with Capstone 5. Ubuntu's version 4 produces different code.
- Ubuntu's glslang has no C call to name a shader's entry point
  (`vk_entry_point.cpp`).
- Translated code copied from the Windows folder froze after the first movie;
  the same sources translated afresh did not. Why that copy differed is unknown.

Later the same day the release zip was set up on Ubuntu from scratch, translating
there with Capstone 5 (under 4 minutes), then started with `play-linux.sh` and
driven through a lesson at the 120 setting. Colours looked like Windows.

Not checked: a real graphics card, Wayland, sound, controllers, saves, a full
race, custom tracks. No custom-track banner, no F2 panel, no launcher.

## The Vulkan renderer (2026-12-08)

`tools\replay.ps1 -Vulkan` draws a recording without a window;
`tools\compare_pictures.py` compares the result with Direct3D's. It needs the
Vulkan SDK.

Measured on 17 recordings (single player, races, split screen) on the RTX 5070:

- At most 0.014% of a picture's pixels differ, nearly all by 1 or 2 of 255.
- No draws skipped, no complaints from Vulkan's validation, and the same answers
  to the game's visibility tests.
- Processor time for a four-player frame: 0.85 ms, against 1.85 ms for
  Direct3D, replaying one frame over and over. Not yet measured in the game.
- First frame with our caches emptied: 181 ms; afterwards 49 ms. The driver
  keeps a cache of its own, so a PC's very first run may take longer.

## In the game (2026-12-08)

The game is built with Vulkan where the Vulkan SDK is installed. The launcher's
default renderer is Vulkan; Direct3D can be picked there, and takes over by itself
if Vulkan is missing or will not start.

Vulkan has the whole window and presents to it itself, with a swapchain of its
own (mailbox with vsync, immediate without). The recomp's window thread keeps
the messages, keys, title and F2 statistics, and hands over the panel for us to
draw. `vulkan-1.dll` is loaded only when asked for, so the game still starts on
a PC without it. Resizing, maximizing, minimizing, full screen and the F2 panel
were tried by script.

Measured in a four-player race in a 1280x960 window on the RTX 5070:

| | Vulkan | Direct3D 11 |
|---|---|---|
| Our drawing thread, median | 1.7 ms | 2.4 ms |
| Frame rate late in the race | 114 to 118 | 107 to 112 |

Both fall to about 87 to 110 mid-race, with the drawing thread far from busy:
the limit is elsewhere. **The no-dips target is not met yet.**

The extra objects and ground of big maps (`src\render\scenery.c`) are drawn by
Vulkan too, in every view of a split screen. Tried with 10,000 test trees and
the test hill: nothing from Vulkan's validation, about 120 fps late in the race,
and the quads ride on the hill.

**Update, split screen (2026-12-08).** The same race run as the player would
(no profiling), 1280x960 window:

| Players | Frame rate over 5 s stretches | Our drawing thread |
|---|---|---|
| 1 | 120 throughout | 0.3 ms |
| 2 | 120 throughout | 0.7 to 0.8 ms |
| 4 before | 82 to 108 | 1.9 to 2.2 ms |
| 4 after (two runs) | 114 to 120 | 1.4 to 1.9 ms |

The cause: the old renderer, though not drawing, still cleared its own buffers on
its graphics thread, once or more per view. Clears are now skipped with the
draws. Still short of locked 120: the slowest frame was about 25 ms. In a sample
of the four-player race before the fix, recording the frame for our renderer was
about a fifth of the game thread's working time; that is the next place to look.
The older tables above include the benchmark profiling and the unfixed clears.

**Reliability (2026-12-08).**

- Textures now share 64 MB blocks of graphics memory (`spans.h`), instead of
  one allocation each, which a long session could run out of.
- Shaders and pipelines that take over 4 ms are logged. On a first-ever
  four-player race a few pipelines took 27 to 35 ms; on the next start one took
  5 ms. A list to prepare them ahead could not help the first play, so none.
- The old renderer no longer compiles its shaders ahead of time when ours
  draws. No difference measured in the first minute on this PC.
- Recording a frame costs the game's thread 1.4 ms (median, four players),
  3 ms at worst.
- The Vulkan SDK stays a build requirement (`install-tools.cmd` installs it):
  doing without means shipping about 145 MB of headers and libraries.

Fixed on the way: minimizing the window could make our renderer give up for good
and leave the old one drawing, with Direct3D as well.

**Not explained:** four Vulkan starts in a row ran the intro movie at about
10 fps instead of 30, with Direct3D starts in between at full speed. Five later
Vulkan starts were normal, the first of them on the same build. If it
comes back, keep that run's `run.stderr.log`.

### Left to do

- Race by hand, and listen: scripted runs do not judge how it feels.
- A window outside Windows: the surface, and the keys and messages around it.
- Building the game needs the Vulkan SDK for Vulkan, so `install-tools.cmd`
  installs it (not yet tried on a clean PC). Without it players get Direct3D.
- Model data sits in one 144 MB buffer; Vulkan only promises 128 MB, which
  matters for phones.

## Shaders

The game's shaders are translated to HLSL, and that stays: Vulkan takes them as
SPIR-V. The compiler has to travel with the game, because shaders are built from
the player's disc. **Chosen: glslang**, which reads HLSL and builds for all three
systems. Tried on 2026-12-08 with SDK 1.4.363.0: all 21 shaders of 14 recordings
(7 vertex, 14 pixel) built and passed `spirv-val`. Microsoft's DXC built 16: it
refuses `?:` on a vector, which the translated vertex shaders use. Whether the
built shaders draw the right picture was shown in step 3.

Slots, in one set: 0 the vertex shader's constants, 1 the per-draw values, 2 the
vertex data, 3 the four textures, 7 their four samplers.

### Should setup build them in advance?

Not for ours, as far as measured: a demo run builds about 21, the slowest frame
with a build was 0.27 s, and each is saved for next time. Vulkan adds a second
cost, the pipeline made from shaders and settings; keeping the driver's pipeline
cache on disk is the usual answer. Neither can be shipped to players: both come
from the game's shaders, and the cache also from the graphics driver.

### The slow first start

A new copy ran at about 10 to 12 fps for its first minute or more, and at full
speed from the second start (2026-12-08, measured from the release zip). Emptying
only the **old** renderer's `recomp\shader-cache` brought the slowness back. That
renderer still builds its shaders at start, on up to 12 threads, although ours
does the drawing. Fix: stop it doing so (step 5 removes it altogether).

## Custom maps, menus and view distance (2026-12-08)

- **White race pictures after a custom map:** the track code saved the menu's
  picture list before a race and wrote it back afterwards, but the menus load their
  pictures again after a race. It now puts back only what it put there, and loads
  the track's own picture again after a race.
- **Frozen ATV picture after a custom map:** the renderer kept every picture the
  game drew (a race's TV screen) for good and showed it for any texture later at the
  same address and size. A target is now dropped when new texture contents arrive at
  its address and it has not been drawn for 8 pictures (`overwritten` in
  `vk_renderer.c` and `renderer.c`).
  It is kept when the new texture is all zeros (the card drew a picture there for
  the game to use: the track loading screen's panels) or the target was shown as a
  texture in the last 8 frames. Before that, the loading screen was black.
- **`QPR2_VIEW_DISTANCE`:** multiplies each track's `mDrawDistance` (offset 0x0C of
  its settings record; the fog is a fraction of it). Off unless set. Dunes at 4x
  (2800 m) ran and drew far scenery that 700 m does not. Not yet known: whether
  riders far ahead are drawn, how the sky and depth precision cope, and the cost on
  other tracks. It also runs on Windows (4x Dunes raced fine, lighthouse far off
  drawn). The same multiplier stretches the 120 m the scenery loader gives each
  object (`Object_SetFadeDistance`, 0x000241A0, a hook in `recomp_glue.c`); this
  is a guess at what hides far objects and effects, **not yet shown** to bring back
  barrel smoke, rider shadows or the quad antenna, whose own distance checks are
  still unfound. `QPR2_NO_TARGET_TEXTURES=1` turns off showing render targets as
  textures (a test switch).

## Atmosphere (2026-12-09)

An opt-in look, **off unless chosen**: the launcher's Graphics page has
"Atmosphere" (Off, Subtle, Rich), which sets `QPR2_ATMOSPHERE` to 0, 1 or 2. It is
a pass over the finished picture (`src\render\vulkan\vk_atmosphere.inc`, included
by `vk_renderer.c`), so it changes nothing in the game's logic or its 60 Hz step,
and it leaves the game's own picture alone: the result goes to a copy that the
window and `VkRenderer_Save` show, while the game's effects keep sampling the
original. With it off, nothing of it runs.

What the game gives us, found by looking at recorded frames:

- The camera. The first solid world draw after the sky carries the matrix in
  c96..c99 (the same one `scenery.c` uses). Its z row is `a * w + b` times the
  w row, so the depth buffer holds `a + b / w`, and `w = b / (depth - a)` is the
  distance along the view. On Dunes: `a = 1.000715`, `b = -0.5004`, so the near
  plane is 0.5 and the far plane 700, the track's draw distance. Pixels the depth
  buffer never took (depth 1) are sky.
- Each pixel's direction in the world comes from the matrix too, so "up" and
  "toward the sun" can be told. The world is y up.
- **The game's fog is not in the render state.** Ground draws have the fog mode
  "from the vertex shader" (0) and a placeholder colour (0.30 grey on Dunes), and
  the vertex shaders compute the fog themselves. So the pass takes its haze colour
  from the view's own sky (an average, weighted toward the horizon), a pale blue
  when no sky is in view, and its reach from the far plane (0.55 of it). Only
  a linear fog set in render state would be used as it is.
- Split screen: every view is found and treated on its own (four were seen).

Effects, as proposed and what was done:

| # | Effect | Cost on an RTX 5070, 1920x1440, four-player frame | State |
|---|---|---|---|
| 1 | Soft depth haze: starts at 0.2 of the reach, fades in with distance, thins upward, in the sky's colour; warmed toward the sun; a glow over the horizon sky | +0.08 ms of 0.18 | **Subtle** (haze 0.30) |
| 2 | Light shafts: 24 steps toward the sun over bright sky pixels, so bright sky shows through gaps and over the ground | +0.18 ms in all with 1 | **Rich** (haze 0.50 and shafts) |
| 3 | Water shading (sky reflection, depth tint) | done for water added in the Studio (`vk_water.inc`), not for the disc's | Nothing in a recorded draw tells water from other see-through surfaces. It needs the track's water plane, or a marker on the draws, found first. |

The sun is found per view by a small pass that reads a 16x12 grid of the view's
sky and takes the centroid of the bright part (luma over 0.55). No bright sky in
view means no sun, so no shafts and no warm tint; the haze alone stays.

Seen: Linux llvmpipe (`/root/atmo-test` in the Ubuntu under Windows; a replay of
`logs\split-test\now\frame-155.qpr2` at scale 2) and the RTX 5070 draw alike
(mean difference between them 0.75 of 255 with the effect off, so the effect is
the same pass on both); Vulkan's own checks gave no complaints with it on.
Level 1 differs from off by a mean of about 2 of 255, level 2 by about 10.

Limits:

- The HUD is drawn after the sky without depth, so it looks like sky to the pass.
  It is faintly lit by the horizon glow and can feed the shaft search where it is
  bright. Not yet masked.
- The sun is the brightest part of the sky, not the game's own sun, which is not
  known (a sky with no bright patch gets no shafts).
- It does not fix the game's own fog; on tracks whose fog is heavy it adds to it.
- The picture is made at the end of the frame, so effects the game puts on
  top after the world (HUD, dust) are inside it; true "volumetric" light through
  dust would need the pass between the world and those draws.
- Not raced by hand: checked on recorded frames only, in the Windows build
  (`rebuild-and-run.ps1 -Mode Play -BuildOnly` links) and with a replay on Linux.

### More looks, same pass (2026-12-09)

Three more options share the atmosphere pass and are off unless chosen in the
launcher: `QPR2_BLOOM` (0 off, 1 soft, 2 strong), `QPR2_GRADE` (0, 1, 2) and
`QPR2_FXAA` (0, 1). Any of them turns the pass on, and each works with or without
the atmosphere setting. They apply inside the views the pass finds, so in races
only, not in menus.

- **Glow:** 20 taps around each pixel; only ground, rider and chrome pixels glow
  (not the sky or the display, which the pass cannot tell apart from sky;
  an early version with all pixels made ghost copies of the HUD text).
- **Colour and contrast:** a mild S-curve, slightly more colour, corners darker.
- **Edge smoothing:** a crude one, a blend with the four neighbours where
  brightness jumps. It also softens fine texture a little.

Looked at on a recorded four-player frame (Windows replay); not yet raced.

`QPR2_SHARPEN` (0, 1, 2) was added the same way: it adds back the difference
between a pixel and its four neighbours, capped, to bring out texture detail.

`QPR2_SKY` (0, 1, 2) touches only sky pixels (depth never written) that are blue or
white (blue at least 0.85 of red, which leaves the orange and red of the display
alone): it adds back cloud contrast against a ring of neighbours, more colour,
and a blue that deepens up the top half of the view. It works on the game's own
sky; a better sky picture is still a texture job. Ideas for later, not done:
weather and time of day (night, rain, snow) per map, which needs the pass to
know the track and, for rain and snow, a particle layer in the world.

### Finding the views on other tracks (2026-12-09)

A view's camera is the first ground draw after the sky. Views with no sky (a rainy
night track in the demo frames) now fall back to the first perspective,
depth-writing draw with a unit matrix, in a view at least 300x220 of the 640x480
(so menu previews are left alone). Its depth is still read right (depth is
`a + b / w` for every draw of a view), but it has no direction: no sun, no
shafts, no horizon, only distance haze. A clear of the screen starts a new view.
`QPR2_ATMOSPHERE_LOG=1` prints the first 50 screen draws and any camera found.

Replayed on 17 recordings: every race view, split screen included, and the
sky-less rainy demo frames get the pass; menus do not. Still unseen: a real night,
snow or custom-track race, and a snow sky.

## Effects and the on-screen display (2026-12-09)

The effects (atmosphere, glow, sky, sharpen, edge smoothing, contrast) used to run
over the finished frame, display included. The display over the sky was then
treated as sky and its edges sharpened, which drew halos round it. Now the scene is
copied just before the game's first display draw (one that blends and ignores
depth), the effects are made from that copy, and the display is added back exactly
as drawn (`over` in the shader). If no such draw is seen the effects work on the
whole frame as before (split screen: only the first view is protected).

Tamed after play: Sky uses wide rings only (the narrow ring turned the sky's own
dither into grain); Glow adds at most 0.2 and starts brighter; light shafts add at
most 0.25. Checked on Linux in a scripted race with all three at their highest:
the display is clean over sky and ground. Not measured: the cost of each effect.

## Anisotropic filtering (QPR2_ANISO)

`QPR2_ANISO=2|4|8|16` turns on anisotropic filtering for every sampler (clamped to the card's limit, logged as
`[VULKAN] anisotropic filtering Nx`); the launcher's "Texture sharpness" sets it (default 8x). It needs the device
feature `samplerAnisotropy`, which the renderer now asks for when the variable is set. Tested on llvmpipe (software
Vulkan) only: it turned on with no validation messages. Real multisampling (MSAA) was not added: the renderer
switches render targets mid-frame with load/store passes and reads targets back, so a multisampled target would need
resolves at every switch. Edge smoothing is FXAA (a pass over the finished picture) plus the render scale, which is
supersampling.

## Finding a wrong-looking spot: QPR2_VK_SKIP

`QPR2_VK_SKIP=<words>` leaves out one kind of draw, so a spot that looks wrong
(a white cover, a shine) can be tied to the kind that makes it. Words, comma
separated: `add` (blended draws that add to what is there: light, glow, haze),
`blend` (every blended draw), `nodepth` (draws with no depth test), `nowrite`
(draws that do not write depth). The log prints the setting at start. Try one
word at a time at the spot. Found on 2026-12-10: a report of a white cover on
half the screen in the second half of Swamp1 (not reproduced yet).

The launcher has these as four switches on the Advanced page (testing), so they
can be combined without typing: they set `QPR2_VK_SKIP_ADD`, `_BLEND`, `_NODEPTH`
and `_NOWRITE` to 1. Rule for the future: a test setting that helps find a
problem gets a switch or choice on the Advanced page, marked "(testing)".
The last four (frame-pacing log, game call log, saving pictures for a flicker
test, picture delivery) were removed on 2026-12-17 ahead of the final release;
their environment variables still work: `QPR2_SMOOTH_LOG`, `QPR2_TRACE`,
`QPR2_SMOOTH_DUMP`, `QPR2_VK_SYNC` and `QPR2_VK_PRESENT`.

Narrowing the added light (2026-12-10): on Swamp1 the white cover goes away with
"Leave out: added light". (The launcher switches below were removed on 2026-12-11; the environment variables `QPR2_VK_SKIP_*`, `QPR2_VK_ADDLOG` and `QPR2_VK_KEEP_ALPHA_LIGHT` still work.) The Advanced page split that group: depth tested or
not, source factor one, alpha, or other, and "List the kinds of added light
drawn" (`QPR2_VK_ADDLOG`) prints each kind with its draw count. On the test
track one kind is an untextured 6 vertex quad blended with one minus destination
alpha; if the picture's alpha is not what the game expects, such a quad would
add far too much light. Not confirmed.

Swamp1 white cover, findings (2026-12-10, from a player's game.log): it goes away
with "Leave out: other kinds of added light" and with the world group. In that
group the log shows one kind: an untextured 6 vertex quad, source one minus
destination alpha, destination one, depth tested, no depth write, drawn every
frame in a race. It adds light only where the picture's alpha is low, so
something leaves too little alpha under the leaves. The clear sets alpha to 1
and every colour write mask includes alpha, and the texture decoder gives alpha
255 for formats without it, so the cause is not found. `QPR2_FULL_ALPHA` (1: solid
alpha tested draws, 2: all solid draws write alpha 1) is a test for it, in the
launcher as "Solid draws write full alpha (testing)". `QPR2_VK_ADDLOG` also logs
clear flags and colour write masks ([WRITELOG]).

## Scenery detail distance and model distance log (2026-12-10)

- `QPR2_SCENERY_DETAIL=1..10` (environment variable only; its launcher setting was removed on 2026-12-11, no visible effect) multiplies the
  InstanceInfo.txt distances: LODRANGE (how far each detail level reaches), OFFDIST and BLENDOFFDIST (where
  an object stops being drawn). Done in `decomp_000957A0`, a C version of the file reader.
- `QPR2_VK_DEPTHLOG=1` (environment variable; the launcher switch was removed on 2026-12-11) prints each kind of model drawn with how near
  and far it was drawn. Rider and quad models were all drawn out to about 55 m with no step in detail, so
  the choppy-at-distance look is not a mesh swap; animation rate is the next thing to check.
- A hook must not call the function it replaces: the original name now leads to the hook (it recursed and
  crashed). Reimplement the function instead.

## Swamp1 white cover: solved by leaving out one quad (2026-12-10)

The cover is the untextured quad drawn with source "one minus destination alpha", destination one, depth tested, no
depth write. It adds light only where the picture's alpha is low. A screen with no alpha (every pixel reads 1) makes
it add nothing, which fixed the cover, but writing no alpha to the picture also made riders beyond about 50 m
disappear for a player (cause not found; the alpha log shows no other draw reads the picture's alpha). Leaving the quad
out has neither problem, so it is now left out by default; `QPR2_VK_KEEP_ALPHA_LIGHT=1` (launcher: "Keep the light
that depends on picture alpha (testing)") puts it back. `QPR2_VK_NOALPHA` is removed.

## Flicker above 60 fps: what is known (2026-12-11)

User report (Windows and Linux, Vulkan): far riders and vehicles, and the sky, jump between two positions
very fast above 60 fps; near riders do not. Neither "Smooth moving things" nor "Picture delivery" fixed it.
Checked: racer positions change every game frame at every distance; about 96% of objects pair with the previous
frame at every distance; none count as jumped. Not reproducible on the Linux test harness: it renders in software
and shows mostly repeated pictures, so real pacing never occurs there. Next step needs a trace from a real PC:
launcher Advanced "Frame-pacing log (testing)" (`QPR2_SMOOTH_LOG=5`) writes `[SEQ]` lines (new game frame or
not, how far on it is, ms since the last picture) plus `[PACE]` summaries into game.log. A picture's part going
backwards inside one game frame, or a new frame taken when the last was far from done, would explain motion that
goes back and forth.

Flicker above 60 fps, second look (2026-12-11, user's RTX 5070 at 144 fps): the pictures' timing is steady
(`[SEQ]`: 2 or 3 pictures per game frame, the position within the frame climbs 0.4 a picture, never back). The sky
as a whole flickers. In the main picture the sky is the first draw: 165 vertices, depth test on, depth write off,
depth function always, paired with the previous frame like the rest. The unblended draws are few (about 4%). To
see what moves between pictures: launcher Advanced "Save pictures for a flicker test", which saves 6 game frames
(4 pictures each) to `logs\dump` after 60, 90 or 120 s. Hypothesis to check: the sky dome's vertices are not
blended when they moved more than `QPR2_SMOOTH_REACH` (0.8 m) in a frame, and then the dome is shifted against the
camera that is blended.

Flicker, third look: the saved pictures (launcher Advanced "Save pictures for a flicker test") show the sky and
scenery steady within a game frame, so the blend itself is right. `QPR2_SMOOTH_LOG=5` now also prints
`[SHOWN] #n image k result r` for each picture handed to the window, numbered like the `[SEQ] #n` lines, so the order the
pictures reach the screen can be compared with the part each was made for.

## What hills hide is not drawn (2026-12-22)

Reported: many objects behind a mountain, none of them in sight, and the frame rate fell. The game sends every object within the draw
distance, and our ground is drawn after them (their draws bring the camera), so all of them were shaded in full and then
covered, in every picture.

`vk_hidden.inc` now asks before each draw whether anything of it can be seen. `scenery.c` keeps the lowest height in and
around each square of the map (`LowGround`: from `ground.tiles`, or for a map up to 1024 m from the heights in `terrain.json`, read
again when that file changes). For a direction from the eye these give how steep the hills rise up to each distance, worked out only for
the directions asked about. An object is left out when they rise above the top of its box in every direction it covers,
or when the box is past a side of the view. Drawn as before are: models with bones, points sent anew each frame, programs that do
more to a point than place it with c96..c99 (`only_places`), anything while a visibility test counts, and everything when the
camera found is not within 8 m of one of the game's. The game's own tracks have no such heights, and are drawn as before.

`QPR2_DRAW_HIDDEN=1` draws everything. Every 1800 pictures the log says how many draws were left out:
`[HIDDEN] of N draws a picture looked at, ...`. A high "shape not known" means the game places its objects in a way
`only_places` does not follow; the game's programs come from the disc and could not be read where this was written.

`tools/test_hidden.py` draws 600 objects round a mountain from 44 places with and without this: the pictures must be the same to the
pixel. With the box's top taken too low on purpose, 19 of the 44 differ.

Also:

- The shadows of quads measured the points of riders by reading them back from the card's memory, in every picture. They are now read
  from the frame itself.
- Smoothing (above 60 fps) held each object against every other of its kind. One that stands still is now found by its
  place (`find_standing`). 900 objects of one model, on the machine this was written on: 3.9 to 1.5 ms for each game frame, and
  1.4 to 0.9 ms for each picture.
- Every 5 seconds the log says what the graphics card took and how many frames the game made (`[LIVE] the graphics card took`).

## The rest of the picture gone after the ground (2026-12-23)

Reported from tests 13 and 16, on custom maps only: palm trees without leaves, riders invisible once put back on the track, no race
display and no pause menu. The ground of a large map (`ground.tiles`) is drawn by index since test 11 and bound its own buffer of indices.
The game's is bound once, as a picture begins, so all that the game drew by index after our ground took its points from the ground's list.
Solid things come before the ground and were right. `draw_scenery` now binds the game's again. The passes of ours that go in there must
leave the command buffer as they found it: what `bound` covers is cleared, the index buffer is not in it.

The tests missed it because their made-up scenes drew nothing by index. `tools/test_after_ground.py` draws a view with leaves, a card
and a display by index and without, with water, lamps, a light of the map's own and the effects: the pictures must be the same to the pixel.

Found on the way with Vulkan's own checks on: with the effects on, the first picture made its images inside a render pass, and their
framebuffers for a pass that did not exist yet (`atmo_snapshot`).
