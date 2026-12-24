# Challenges of your own

A challenge is a freestyle map with checkpoints, a clock and medals. Three kinds so far:

| Kind | What |
|---|---|
| Hill climb | Get to the last checkpoint, the top, before the time runs out. Medals by the time taken |
| Death run | Each checkpoint gives some seconds more, and fewer each time, round and round. Medals by how many were passed |
| Tower run | High up over ramps, narrow decks, beams, a slalom and gaps to the golden gate. Whoever falls off is put back at the last checkpoint while the clock runs. Medals by the time taken |

## Making one

- **The quick way**: Studio, Maps, **Map library**, **Make a challenge** (or **Hill climb** / **Death run** / **Tower run** under *For* in Make me a map). Choose a
  setting, how wild, and how much time; the course, its checkpoints with a smoking barrel at each side, times and medals are made to fit.
- **On any freestyle map of yours**: with nothing selected, **Challenge** in the panel on the right. Choose the kind, then **Add checkpoints** and click
  the ground, or **Lay them along a trail**. **Work out times and medals** sets them from how long the course is and how much it climbs; every number
  can be typed over. A checkpoint is moved, copied, deleted and undone like anything else on the map; *Number* is its place in the order.
- **A tower run** has two more numbers: how many metres down count as a fall (from the lower of the last checkpoint and the next), and how many falls are
  allowed (0: any number; one more than allowed ends the run). Put a checkpoint on each platform: it is where a rider goes on after a fall. Its *turn* is
  the way they look. Before the first checkpoint nobody falls: ride up the ramp again.
- The course's pieces ("Course beam", "Course gap", ...) are in **My shapes** after the first made tower, to build on by hand. Each begins where the one before ends.
- Checkpoints are taken in order. One counts for whoever comes within its reach from any side, up to 12 m under it or 25 m over it (a jump); on a
  tower only from its own height up.

- **Boost**: *Always there, but it overheats* fills the boost from the start. Each second of it makes it hotter; once too hot it is off until it has cooled
  down. Two numbers say how long it lasts and how long it cools; tricks cool it too. Made hill climbs have it (*Boost* in Make me a map), and no boost pads unless wanted.
- **Prizes**: up to six. A medal (or a better one) opens a rider or vehicle you added, or another freestyle map of yours. Until then it is locked in
  the game, which says what to win: "WIN SILVER ON TOWER EASY". The game's own riders and vehicles keep their own ways. What is no longer there is
  marked. **Clear results** deletes a map's best results, and with its medals its prizes are locked again.

## Playing

The clock's own panel has what matters: metres to the top or the next checkpoint, checkpoints passed, falls, how hot the boost is (the light at the
speedometer shows that too). News, such as a checkpoint passed or a prize won, stands small at the upper edge.

In the game a challenge is in the list under **Challenge** and under **Freestyle**, and for several players under multiplayer freestyle: each has their
own clock, checkpoints and falls in their own view, and the ride ends when the last one is done. The list shows its kind and best result. The ten best results, one
for each player, are kept in `mods\records\<map>.challenge.txt`, and the Studio shows them under the challenge's settings.

On a tower, whoever hangs on an edge without having fallen is put back too, after three seconds of trying to get away. That is not counted as a fall.

## How it works

`src/decomp/challenges.c` (what the game does with it), `tools/challenge.js` (the editor), `hillClimb`, `deathRun` and `towerRun` in `tools/map_maker.js` (the courses),
`COURSE` in `tools/world_pieces.py` (a tower's pieces; `COURSE` in the maker has how far each leads, and a test compares the two).
The Studio keeps a challenge in the map's `track.json` and writes `files\challenge.txt` from it, which the game reads:

```
type hill | death | tower
time SECONDS                  on the clock at the start
add MOST LESS LEAST           death run: a checkpoint's seconds, how many fewer for each one passed, never under
fall METRES MOST              tower: how far down is a fall, and how many are allowed (0: any)
boost BURN COOL               the boost is always there: seconds until it is too hot, and to cool down from there
prize MEDAL KIND NAME         1 bronze to 3 gold; rider, vehicle or map (its folder); up to 6
medals GOLD SILVER BRONZE     hill, tower: seconds taken; death: checkpoints passed
gate X Y Z REACH DEGREES      up to 64, in order; DEGREES is the way a rider put back there looks; a hill's or tower's last is its goal, a death run goes round and round
```

- To the game it is a freestyle ride: the rules only write the seconds a rider has left (rider +B0), which the game shows, counts down and ends the ride
  by. Chosen under Challenge, the ride is turned into freestyle just before it is loaded (`CustomTracks_BeforeRace`).
- A fall uses the game's own way of putting a rider back (`0x264C0`); `dry_ground.c` asks `Challenges_PutBack` for the place.
- Prizes (`src/decomp/prizes.c`) have no file of their own: one is won when `records\<map>.challenge.txt` has the medal. One on a map that is itself locked
  behind this one, round in a circle, is open, and so is one whose challenge is gone.
- The rows are added to the game's panel under the clock (class `0xC0350`, a row by `0xC0290`) in `show_rows`. Heat is written into the quad's boost tank (+1114).
- A new kind of challenge: a value in `challenges.h`, its rule in `Challenge_Step`, its rows in `Challenge_Row`, and an entry in `CHALLENGES`
  in `challenge.js`.
- The medal times of made courses are three speeds on the level (21, 18.5 and 16 m/s), less uphill and round corners (`rideTime`).
