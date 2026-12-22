# Overpower Racing 1.0.14

Play ATV: Quad Power Racing 2 natively on Windows and Linux, from your own disc image. This download holds no
game. The Studio, for making maps, vehicles, riders and music, is in **beta**.

## New in 1.0.14

- Studio: **earlier versions** of your maps. Every Save is kept: the Map tab, Versions, lists them, goes back to
  any of them (what you had is kept too) and names the ones to keep for good. A deleted map can be got back at the end
  of the Map library.
- **Smoother above 60 fps** (experimental, Vulkan). Every quad, rider, wheel and the camera is now moved by its real place and
  turn between the game's frames. At speed, tyres and whole quads could be mixed up with each other and jump; far out on large maps the smoothing
  stopped in turns. Wheels now turn smoothly too. The game still runs at 60, so it plays the same.
- Above 60 fps the mud on tyres covers the whole tyre, the light on wheels and riders is steady, and so are the
  shadows under quads and the sun on the game's own tracks. Riders no longer shudder, and their shadows no longer
  flicker, when other riders are close. In a boost the exhaust flame stays on the quad and the shaking of the screen
  runs as smoothly as the rest; pieces of the race display no longer change places.
- **Riders far ahead are real models** at any distance, on every track. The game showed them as flat pictures from 16 m
  on, one of which was renewed per frame. `QPR2_RIDER_CARDS=1` brings the pictures back.
- Fixed: on large maps the ground grew brighter and darker with what was in view, and the sun could shine through
  hills in some frames and not in others. Also at 60 fps.
- New frame rate **Match my screen**: as many pictures as your screen can show, also when that varies; and 240.
- Studio: **Test in game** goes straight into your map, without the title and the menus, and **Test from here** (Shift + T)
  starts you at the spot you are looking at, facing that way. The first time for each mode you choose Race, Freestyle or
  Challenge once by hand; the game remembers the way. B brings the menus back. Pressing Test again closes the last test.
- Studio: **lamps are objects** now (Add, Lamp): place, move, duplicate, copy and paste them, also into another map; repeat one
  in a row, or keep a post and its lamp together as a group. Copies keep the colour, reach and strength.
- Studio: **water** on your own maps (Add, Water): pools, lakes and rivers with waves, reflections and depth, in a
  colour you choose. Riders splash through it and come off where it is deeper than 1 m. Seen with Vulkan only.
- Studio: **boost pads**, an ordinary and a strong one. Riding over one boosts any rider without using up their own boost.
- Studio: **one panel for every setting**, on the right, with three tabs: Tool, Layers (**L**) and Map (**M**). The bar along
  the top and the windows over the view are gone, so there is more to see of the map. Add is with the tools on the left, and
  deleting a map is done in the Map library alone.
- Fixed: on a map with much in it, palm leaves, all text of the race display and the pause menu, and riders put back on the
  track could be missing: more model data was sent for each picture than there was room for. Solid objects could also take the
  memory the game needs for the riders and their quads.
- **F8** in the game saves the picture you see together with everything it was drawn from. If something looks wrong, press it,
  then Save a report in the launcher: it makes one file, `logs/report.zip`, with the log and that picture in it.
- Studio: the view is never blank without a word. Where a browser cannot show 3D, or stops doing so, you get the flat map and a
  note saying why; a single object that cannot be drawn no longer takes the rest of the map with it.
- Studio: **trail points** can be picked with the Edit tool too, singly, a stretch at a time (Shift+click) or all, and moved,
  widened or deleted together. All a trail's settings, Shape the ground included, are in the panel on the right. The Layers tab
  shows, hides and lists them. **Q, W, E** switch between moving, turning and scaling.
- Studio: **Height view** of a trail (large maps; Road tool, then the button or H). The trail from the side, from start to
  end: drag the line up or down for hills, peaks, flat tops and kickers, or draw the height you want. Part (or Shift + drag)
  chooses a stretch to make one even slope, smooth, level or raise. It shows how high and how steep, and marks the place in 3D.
- `build-linux.sh` now also makes the **AppImage** from your disc image.
- Studio: shape the ground under **part of a trail**. Pick a point for one corner, or Shift+click a second point for a
  stretch; the part is shown in orange and the rest of the track keeps its ground.
- Studio: "Keep jumps and bumps" raises, banks and adds berms without levelling what is there; "Replace my last try"
  lets you change the numbers and press again without stacking.
- New shadows for quads and riders on your own maps (Vulkan renderer), made anew for every picture from the very parts
  being drawn: limbs, wheels and lean included, right in the air, on slopes and in split screen, at any frame rate.
  The shadow stays steady while a rider blinks after a crash, and is no longer a long smear under riders far ahead or just
  put back on the track. All eight riders have one at the start line too.
- Above 60 fps on the game's own tracks a quad's shadow no longer grows or twists for a moment when the quad pitches
  steeply or is knocked about.
- **Faster with many objects**. On your own maps, what stands behind a hill or outside the view is no longer drawn. Above
  60 fps a wood of the same tree no longer costs far more than one of several kinds.
- **Up to 4000 objects on a map** (900 before). Solid objects share 90,000 triangles; past that they are drawn but not
  solid. The Studio warns before either limit.
- Large maps: the ground no longer changes its detail in steps as you ride; it goes over smoothly, and full detail
  reaches twice as far.
- Large maps: fixed a way the ground could be drawn in the wrong place, as a second map, or vanish for a while, when the
  view changed quickly. Above 60 fps it no longer shakes in the air.
- Light on your own maps matches: a shadow now takes away the sun and leaves the sky's light, the same for quads,
  objects and hills. The ground of large maps gets darker and brighter with the map's light, as the quads do, so maps
  with dusk or night colours look darker than before.
- Fixed: a night, dusk or other look coloured the menus, loading and result screens too. A look now lights the track
  itself and tints only the sky; menus and the race display keep their own colours. Open an older map that has a look
  in the Studio and save it once to get the new light.
- The Studio's 3D view shows the light of the chosen look, the **shadows** of hills and objects as you edit, and the light of
  your **lamps**. Drag a lamp's dot to move it. Show, Shadows and lamps turns this off.
- Fixed: objects and small maps made in the Studio were lit twice, the second time from the wrong side.
  **Save your map again** (and make your own models again) to get this.
- Large maps no longer stop for a moment as you ride from one part into the next.
