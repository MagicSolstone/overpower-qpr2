# Overpower Racing 1.0.9

Play ATV: Quad Power Racing 2 natively on Windows and Linux, from your own disc image. This download holds no
game. The Studio, for making maps, vehicles, riders and music, is in **beta**.

## New since 1.0.8

- Fixed: shadows of quads and riders on your own ground now include the tyres, the fenders and the rest of the
  quad, not only the body, and a quad and its rider no longer shade themselves (Vulkan renderer).

## Also since 1.0.7

- Fixed: the shadows of quads and riders on your own ground no longer flip or clip through the terrain on hills
  and curves. They are now drawn from the sun's side with a camera of our own, so they lie right on slopes,
  follow a quad in the air, and a quad does not shade itself (Vulkan renderer).
- Lamps on your own maps now cast **shadows** from what you can see in the way, such as walls, objects and quads.
  The shadows are soft and only come from what is on screen.

## Also since 1.0.6

- Studio: **lamps** for your own maps. Under Look, Lamps, add street lights anywhere: each has a colour, a reach
  and a strength, and lights the ground, quads and riders around it in the game (Vulkan renderer). Good for
  night maps.
- Fixed: the shadows under quads on your own ground flipped upside down and flickered at the start line.

## Also since 1.0.5

- Quads and riders on your own ground now cast the game's real shadow: the outline of the quad and the rider,
  the same as on the original tracks, and your own quad has one too. It replaces the soft oval of 1.0.5
  (Vulkan renderer). Not yet looked at in split screen.

## Also since 1.0.4

- Fixed: the Studio sat on **Loading...** for ever on a map brought over with a track pack, when its name had a
  space in it. If a map cannot be opened now, the Studio says why.
- A track pack now carries your own shapes that are placed on the map. Export the map again with this version to
  get them across; a pack made with an older one does not have them.
- Studio: maps with their own ground can have **cast shadows** from hills and objects. Tick it under **Map
  settings**, Look, and save.
- Quads and riders cast a shadow on your own ground (Vulkan renderer).
- Studio: fog controls on the Look page, and a map's light now tints the objects as well as the ground.
- Studio: **New track** has its own window, and a custom map can have its own icon on the Track Select strip.

## Also since 1.0.3

- Studio: a new map screen. The bar along the top holds the settings of the tool you are using. The right panel
  shows only what you have selected, with **Put on ground**, duplicate, delete and its values, whichever tool is
  active. Placing things is under **+ Add object** (**A**), finding them under **Layers & list**, and weather,
  look, ground, track card, flyover and checks under **Map settings**.
- Studio: AI line points can be edited one at a time or the whole line at once from the right panel.
- Studio: the **Map** view is drawn by the 3D renderer, so it stays sharp when you zoom in.
- After a race, Rider Select and ATV Select show the rider and quad again instead of a picture left from the race.
- Custom race maps start with no records. Freestyle medal targets are as before. A map you have already played
  keeps its records; delete its file in `mods/records` to clear them.

## Also since 1.0.2

- Studio: ten more ground paints on large maps: loose mud, loose snow, ice, wood planks, sand bank, rock face,
  moss, forest gravel, concrete and rocky snow.
- Studio: respawn boxes no longer end up across the road. New race maps place them outside the loop, the race
  route removes any across the road, and **Check** warns about them.
- Studio: a map with more than about 900 objects leaves some of them out of the race. The Scatter brush stops at
  900, and **Save** and **Check** warn above it.

## Also since 1.0.0

- Studio: make forks in the AI line. Select a point, **Start a fork here**, click out the other way, then click a
  point further along to join it. **Remove this side of the fork** takes one away.
- Your own free-roam maps no longer put you back for driving far from where you started.
- Studio: the AI line shows the room on each side and, in dashed red, where the game puts a rider back. Its
  points are orange and bigger, and you can drag the room wider or narrower.
- Studio: select many line points, or the whole line, and set their room at once.
- Studio: change the brush size while painting. **Ctrl+wheel** changes the size, **Alt+wheel** the strength, and
  the ring goes from green to red with strength. Strength now counts for Smooth and Flatten too.

## Updating

Install over your old copy. Export your mods and save first (**Mods** tab, **Export all**), or copy your game
folder somewhere safe.

## Known problems

- On a free-roam map a crash can still put you back on the map's old driving line. The reset fix has not been
  tried in play.
- Computer riders on a fork made in the Studio have not been watched in play.
- The new ground paints have not been driven on to check their grip. Ice looks almost black.
- The 900 object limit was measured on Windows with palm trees. Other objects may differ a little.
- Custom **challenge** maps share the original challenges' medals.
- Large maps, rarely: in big jumps at high speed, what looks like a second ground has been seen. We could not
  reproduce it. If you see it, use **Save a report** before starting the game again.
- Setting a new lap time on a custom race map has not been tried.
- Tested on one Windows PC and on Linux under WSL. Not tried: other graphics cards, several real controllers,
  Steam Deck.
- Quad and rider shadows on your own ground have not been looked at in split screen or on Windows.
- No Android version.
