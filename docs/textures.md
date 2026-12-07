# Replacing textures

You can swap any image the game loads for your own. First confirmed
2026-12-07 with PlayStation button pictures in the menus.

## Use replacements

Put them in `mods\textures\`, named after the image they replace
(`tex_8B06FCBC.dds`), and start the game as usual. Remove the folder, or the
file, to get the original back. The folder is ignored by git, because
replacements made from game art must not be committed.

The run log says `[TEXTURES] replaced with ...` for each one used.

## Find the image to replace

Save every image the game loads while you play. Only what gets loaded is saved,
so visit the screens and tracks you care about.

```powershell
New-Item -ItemType Directory -Force logs\textures; $env:QPR2_TEXTURE_DUMP = "$PWD\logs\textures"
```

```powershell
powershell -ExecutionPolicy Bypass -File recomp\rebuild-and-run.ps1
```

Then make contact sheets, biggest first, each image labelled with its number:

```powershell
py -3 tools\dds.py sheet logs\textures logs\textures\sheets
```

One run through the menus into the first track saved 244 images.

## Make a replacement

```powershell
py -3 tools\dds.py png logs\textures\tex_XXXXXXXX.dds picture.png
```

Edit the picture. Keep the same layout; you can make it larger, using
power-of-two sides (256, 512, 1024). Then:

```powershell
py -3 tools\dds.py dds picture.png mods\textures\tex_XXXXXXXX.dds
```

`tools\dds.py` is slow on large pictures and reads only 8-bit, non-interlaced
PNG.

## PlayStation buttons

Needs the button picture saved first (see above).

```powershell
py -3 tools\playstation_buttons.py logs\textures\tex_8B06FCBC.dds mods\textures
```

A becomes cross, B circle, X square and Y triangle. L and R are unchanged.

## Limits

- The game still runs in the console's 64 MB. Replacements here are
  uncompressed, so one at double size takes about 16 times the memory of a
  compressed original. A few are fine; replacing everything this way is not
  expected to fit, and that has not been tried.
- A replacement file may be at most 12 MB (checked when it is loaded).
- Only DDS replacements have been tested. PNG, TGA and BMP files are accepted,
  but whether the game's loader decodes them is unchecked.
- Images the game builds or loads another way (video frames, and anything not
  in the saved list) cannot be replaced like this.

## How it works

The game loads its images with the library function
`D3DXCreateTextureFromFileInMemoryEx`. `src\render\textures.c` runs as that
function starts, checksums the file the game is about to load, and if there is
a replacement with that number, points the call at it instead.
