# Building new vehicles: what works, what does not yet (December 2026)

Based on the file formats and earlier race tests in [vehicle-format.md](vehicle-format.md). The points marked "not checked" have not been looked at in the running game.

## What you can do today

| Want | How |
|---|---|
| A new vehicle with its own place on the select screen | "Copy this vehicle..." (up to 21 copies) |
| One that is nothing like a quad (mower, wagon, kart, truck, boat, couch) | "New vehicle" on the Vehicles page; then change any part |
| Any part in another shape | Add parts, "Shape": pull the points round it |
| A model of your own as an extra part | Add parts, your own model |
| Its own numbers, menu card, paint, rider position | The Studio's pages; the copy has its own files |
| Parts from another vehicle | "Parts and layout", "Part models" |
| Your own part shapes | "Import a model"; several files at once, named after their parts (`my_Body.glb`, `my_FLMudguard.glb`) |
| Parts in different places (longer, wider, raised) | Drag the points in "Parts and layout"; wheel points move `WHEELOFFSET` with them |
| Different wheel sizes, **for driving** | "Wheels and suspension": each wheel has its own `WHEELRADIUS`, width and travel |

Some parts cannot be replaced ("this part's model cannot be replaced yet"): their files hold no ordinary mesh.

## The frame

A vehicle is a set of part models, each placed at a named point of `<Name>.pts`, plus `WHEELOFFSET` for the wheels. There is no separate frame object: the body model is the frame as far as looks go. So a from-scratch vehicle is a new body model plus moved points, which the Studio already does. What it does not have is a way to preview a whole new set of parts before importing them. Adding a part the game has no slot for is solved: the Studio's Add parts page ("Parts made in the Studio" in vehicle-format.md).

## Wheels: what blocks odd layouts

- **Solved in December 2026:** a vehicle can have its own tires (the Studio's Tires page; "Tires for one vehicle" in vehicle-format.md). The next point is about the set the others share.
- **Looks are shared.** The tyre models are one set for every vehicle (`Cars\Generic\<surface>_wheel_*.rom`, ATC having its own front wheel). Changing them changes everyone's wheels, and a vehicle with a different radius shows the common tyre at the common size. Per-vehicle wheel models need a small game change where the wheel files are loaded (not written). The file overlay's per-vehicle trick used for animations is not enough on its own, because it only knows the player's vehicle, and computer riders would get the same wheels.
- **Six wheels: not checked.** `.params` starts its wheel list with `NWHEELS`, but whether the game's physics, suspension, wheelie and bicycle code loop over that number or assume four has not been looked at. The model side has four wheel files and four wheel points. A safe first version would draw extra wheels as part of the body model while the physics stays on four; a model imported as the Body can already contain them (they will not turn or move with the suspension).
- **Wheelies and leaning** use the wheel positions and the ATV block in `.params`; very unusual layouts (three-wheel, very long) are untested and may tip or behave oddly. Try the numbers in a race.

## Next steps, in order

1. Instrument the wheel loader and the physics loop to see whether `NWHEELS` can be other than 4.
2. ~~Per-vehicle wheel models~~ (done).
3. A 3D preview that shows several new part files before importing them.
