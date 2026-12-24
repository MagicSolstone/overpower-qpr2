# Make me a map

Studio, Maps, **Map library**, **Make me a map**. Choose a setting, a size, how hilly, and Race or Freestyle; a map is worked out at
once and shown. **Another one** (or Space) throws the dice again; tick *the land*, *the road* or *the scenery* to keep that.
**Make this map** makes an ordinary large map of it, which can be changed like any other. Nothing is sent anywhere: it is rules
and dice, on your own computer. A 2 km map takes about 20 seconds to make, a 4 km one about a minute.

- **How wild**: Easy, Racy, Wild or Insane sets hills, mountains, jumps, their size, set pieces, banks and corners at once; each can be changed after.
- **Race**: one closed road with straights to jump on and hairpins between them, banked with a wall of dirt outside, jumps all along it, set
  pieces (cliff climb and drop, giant jump, deep dip, row of jumps), the game's own arrow boards at sharp corners, the start where it is straightest, checkpoints with a smoking barrel
  at each side, and the computer riders' line. One or two real **mountains** (45 to 190 m on top of the land) stand where the road goes over them; on the way
  down it leaps off cliffs (15 to 58 m from lip to foot) onto a ramp below.
- **Boost pads**: none unless you ask, for every kind of map; the slider goes up to lots. Launch ramps to rock tables and ledges keep theirs, as nothing else gets up there.
- **Freestyle**: stunt areas joined by tracks with jumps. Choose which kinds there may be: an arena after the game's own freestyle
  stadium (blocks with ramps on every side, walls along both sides), terraces on three levels, a hill on a
  hill, a bowl, rows of jumps, a half-pipe, a ramp park, and a run with big jumps down from the highest hill. Click an area
  in the picture to see it closely. **Mountains** stand on the land (one on 2 km, about four on 4 km, nine on 8 km): pointed, flat on top, or with a crater, each
  with trails to its top. **Places to find** lie at the ends of narrow trails: a tower ridden up round and round with a lip off its top, decks out from
  mountainsides, boardwalks on stilts with gaps, hidden craters, buttes, stone rings, and rock tables and mountain ledges with sheer sides, which
  only a boosted launch off the ramp before them reaches; a gold marker stands on those. The game's own menu says how long you ride: 1 to 30 minutes.
- **Hill climb**, **Death run** and **Tower run**: a course against the clock, with checkpoints, times and medals; see [challenges.md](challenges.md). A hill climb goes
  up one big mountain (60 m and more) to its top; a death run is a loop; a tower run is a course of decks, beams and gaps on posts.

## How it works

| File | What |
|---|---|
| `tools/map_maker.js` | works a map out: `plan(choices)` gives roads, jumps, water, scenery, start and `height(x, z)`; `fill(plan, cells)` the ground as grids. No page, no disc. The same choices and dice give the same map at any fineness, so the preview is the map |
| `tools/map_maker_page.js` | the page, the preview, and `build()`: `/api/blank`, the tiles to `/api/tiles`, then the editor's own tools (`layCourse()`, `save()`) |
| `tools/test_map_maker.py` | a hundred maps looked over: no road under water, too steep, too sharp or beside its ground, nothing on the road, areas apart and each with a track. In Node or a browser without a window |
| `tools/watch_race.py` | how riders got on in a real race, from the log of a game run with `QPR2_RACE_LOG=1` |

- The road is the cheapest way over a grid of what it costs to go up, through water or near itself (`wayfinder`), from stop to stop
  round a ring, then smoothed until no corner is under 24 m. Up to 14 tries, the best kept. `drawnOut` then makes stretches of it straight and puts
  swings and hairpins between them.
- `jumpsOn` puts the set pieces down first, then as many other jumps as fit where the road is straight. Shapes are in `JUMPS`. The game's own
  tracks were measured for them (2026-12-23): jumps rise 5 to 12 m at 20 to 33 degrees, the freestyle stadium's ramps 5.4 to 8.6 m and its walls 15 m. Gravity is
  strong, so at racing speed a rider flies 15 to 25 m: the ground has to fall away right behind the lip.
- `racePeaks` puts mountains on the loop, away from the start and where the road behind is straight; `withPeaks` adds them to the land before the road is
  laid, so the road is cut into their side. Up to 33 % there, but no steeper down than 13 % on the 60 m before a tight corner: riders came too fast
  otherwise. `leap` finds the straight ways down and makes a level run to a lip, a drop and a landing ramp (`leapAt`), with 65 m to slow down after.
- Arrow boards: `GEN_<setting>_sign_left` and `_right`. On the original tracks (measured from their driving lines) the right one stands where the road turns
  right, outside the corner, its z axis towards the riders. Ours stand on top of the bank where a rider coming in looks.
- Barrels: `layCourse()` in `tools/course.js`, so hand-drawn races get them too when the race is laid. The original tracks have a pair at every checkpoint: oil
  drums (Dunes), totem poles (Forest), flares (Glacier), skulls (Swamp). The red smoke hangs on a point named `CHECKSMOKE` in the model (loader at `0x000324CA`).
- A road's height is the land's, evened out and no steeper than 14 to 26 % by the set pieces wanted (jumps come on top); the land is brought to it, over
  more metres the more it had to move.
- A new setting is an entry in `SETTINGS`: `land` (height), `ground` (surface), `plants`. A new kind of stunt area is one in `AREAS`: `at` (its
  shape) and `jumps`.

- Freestyle: `freestyle()` puts mountains first, then the stunt areas, then the places (`FINDS`), joins each to the nearest and adds ways round. A trail
  too short for its climb goes round by one side; none is steeper than about 40 % except where its ends leave no other way.
- What stands up off the ground is one of your own shapes, solid, made once by `tools/world_pieces.py` (`/api/world`) when a map first needs it: tower,
  boardwalk, deck, stones, the gold marker. Raise `VERSION` there when a shape changes. Ground can not overhang, so anything ridden under or up round
  has to be a shape. Large ones are cut into sections (`sections()`), each an object: what lies further than some 30 m from an object's middle is not
  solid (bigger-maps.md, the world grid). In `FINDS`, `at` is the ground of a place, `model` what is built there, `pads` its boost pads.
- Put back in freestyle: `src/decomp/dry_ground.c`, see "Being put back" in track-format.md.

## Tried in the game (2026-12-23)

Freestyle places, ridden one by one with steering from the log (one rider, headless): the tower up all five floors to its roof, 31 m; the boardwalk over both
gaps; the deck off its end; the rock table and the mountain ledge, both reached at 34 to 36 m/s off the pads. Ridden into a lake over and over, the rider came
back to the shore, then further from it. Not tried: buttes, craters and stone rings; whether the player's own boost gets up there without the pads; 8 km worlds.

Races over mountains near the wildest settings, seven computer riders, 110 s each: 21 to 25 m/s, most put back once or twice in three quarters of a lap,
nearly always at a tight corner on a mountainside. Islands and forest at milder settings: nobody on islands, five times in all on forest.


The jumps and corners as they are now: an insane canyon, a usual snow map and a wild forest for 150 s each. All 21 computer riders rode more than a whole lap; one was
put back once. In shorter races on three maps like them they were in the air 7 to 11 % of the time, on copies of Dunes1 and Glacier2 7 and 3 %; the longest flights were 35 to 108 m, on the originals 26 m.
The freestyle arena was ridden straight on, without steering.

Before that, with the smaller jumps, headless, seven computer riders, 110 to 135 s each: snow, islands and swamp raced for a whole lap or more, at 16 to 23 m/s and
nearly always within 8 m of the middle of the road; two riders of 21 were put back once. Forest, dunes and canyon were raced for part of a
lap without a rider stuck but one. Each kind of stunt area was ridden straight across, without steering. Not tried: 8 km maps, several players.
