# Studio redesign: plan

Agreed layout: the "Studio redesign mock-up" (Library, Vehicles, Riders). Steps 1 to 4 are built.

## Goal

One Studio with a left menu (Maps, Vehicles, Riders, Music, Library). Every section reads the same way: pick on the
left, edit in the middle, preview on the right. A file is imported once and used anywhere.

## Today

* Two pages (`track_editor.html`, `vehicle_editor.html`) served by one `track_editor.py` (about 2,900 lines).
* `mods/files/` is what the game reads. Your own shapes (`mods/models/`) and prefabs are already shared between maps.
* Part models, pictures, rider shapes and songs are imported straight into one vehicle, rider or list. To use one
  again you import it again.

## The rule that keeps this safe

The library holds **your source files** (`mods/library/`: the `.glb`, `.png`, `.wav` as you gave them, plus a small
index of what uses each). `mods/files/` stays the built result, in the same formats and places as now. So the game code
does not change, existing mods keep working, and a redesign fault cannot stop the game from reading them.

## Steps

Each step ends with a Studio that works, so each can be released on its own. They touch the same files, so they are
done one after another.

1. **The frame.** One page shell: left menu, top bar (name, Save, Undo, status), shared styles and controls. The
   existing screens move inside it unchanged. The vehicle page is split into Vehicles, Riders and Music.
   *Done when:* everything the two pages did is reachable and works, and old addresses still open the right section.
   *Built:* `tools/shell.js` draws the name and the section menu on every screen. `/riders` and `/music` serve the vehicle
   page, which shows only that section. The menu has no Library entry until step 2. Undo stays on Maps only, the one
   screen that has it. Checked in a browser with the Studio run on Windows; not tried from a release package.
2. **Library: models and pictures.** `mods/library/`, its index, import by drag and drop, thumbnails, "used in",
   and delete with a warning. Maps' own shapes appear in it.
   *Done when:* a model imported once can be placed on two maps.
   *Built:* `tools/library.py` and `library.html`; `mods/library/<name>/` holds `item.json` and the file as imported
   (.glb, .gltf, .obj, .png, .jpg). "Use on maps" makes the model a shape under My shapes, with a size, a surface
   (its own, a library picture, a game texture) and solid or not; a picture inside a .glb or its material colours
   count as its own. A .obj imported on the Maps screen is kept in the library too. Shapes made before this show as
   "built in": the Studio never kept their files. Deleting an item that is placed on a map leaves the map its shape.
   Maps' "My library" (saved groups of objects) is now called "My groups". `tools/test_library.py` covers one import
   on two maps. Not tried in the game or from a release package.
3. **Use the library from Vehicles and Riders.** "Choose from library" for parts, wheels, paint, rider shape, skin
   and face. Replacing a library file rebuilds everything that uses it.
   *Built:* a "From library" list beside the file buttons for parts, wheels, paint, rider shape (model and
   picture), skin and face; `libpick.js` holds it. `mods/library/uses.json` notes what went where, and anything else
   put into the same place (a file chosen directly, a reset, a swap) drops the note, so replacing a library file
   only rebuilds what still came from it. A copied vehicle keeps its notes. Files chosen directly on those screens
   are not added to the library. Checked in a browser on Windows; not tried in the game or from a release package.
4. **Music in the library.** Songs listed and played there, and chosen for the soundtrack.
   *Built:* the Library holds songs and plays them; every Music row has a play button and "From library"
   (docs/music-format.md, "Playing songs, and songs in the Library"). `tools/test_music_studio.py` covers it.
   Checked in a browser on Windows; not tried in the game or from a release package.
5. **Vehicles and Riders layouts.** Tabs and a preview that stays put (vehicles); the four steps (riders).
6. **Easier starting points.** Download an existing part or wheel as `.obj` for Blender; one-click backup and restore.
   *Built:* the download (docs/vehicle-format.md, "Export"). *Not built:* backup and restore.

Maps keeps its current tools throughout; it only gets the new frame in step 1.

## Existing work

* Nothing is moved or deleted. What is already imported stays in `mods/files/`.
* Older imports were converted to game formats on the way in, so their source files may not be there to adopt
  (to be checked in step 2). Those show as "built in" until you import the source again.

## Backup and sharing

A backup is for your own machine: `mods/files/` holds changed copies of the game's files, so it must not be shared.
Track packs stay the way to share maps. The library download for Blender only ever writes to your machine.

## Open points

* Step 6's part download needs the game's mesh formats read for every part; the Studio already draws them, but the
  wheels' rubber is block data and may come out without it.
* Testing is on Linux here. Windows is not run until you try a release.
