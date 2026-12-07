# Replacing textures

You can swap the game's textures for your own, at higher resolution. The game
keeps its originals and the renderer draws your picture instead, so the
console's 64 MB does not limit it. First confirmed 2026-12-07 with PlayStation
buttons in the menus and 4096x2048 test ground in a race.

## Use replacements

Put PNG files (JPG and BMP also accepted) in `mods\textures\`, named after the
texture they replace (`tex_E575E9F9.png`), and start the game as usual. Remove
a file to get its original back. The folder is ignored by git, because pictures
made from game art must not be committed.

The run log says how many were found, and `[TEXTURES] drawing ...` for each one
used.

## Find the texture to replace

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

One run through the menus into the first track saved 243 images.

## Make a replacement

```powershell
py -3 tools\dds.py png logs\textures\tex_XXXXXXXX.dds mods\textures\tex_XXXXXXXX.png
```

Edit that PNG. Keep the same layout and shape; make it as large as 8192 on a
side.

## PlayStation buttons

Needs the button picture saved first (see above).

```powershell
py -3 tools\playstation_buttons.py logs\textures\tex_E575E9F9.dds mods\textures
```

A becomes cross, B circle, X square and Y triangle. L and R are unchanged.

## Limits

- Only the game's compressed textures can be replaced. All images saved so far
  are; video frames and textures the game draws itself are not.
- A picture is read from disk the first time it is drawn, on the renderer's
  thread, and then kept in memory. Many large ones may cause a pause when a
  track first appears. Not measured.
- Draws that use the renderer's other texture path would show the original.
  None have been seen.
- Turning off hardware textures (`RECOMP_GPU_HW_TEXTURES=0`) turns off
  replacements.

## How it works

- `src\render\textures.c` saves images as the game loads them with
  `D3DXCreateTextureFromFileInMemoryEx`.
- `src\render\hd_textures.c` loads your pictures and registers with the
  renderer (`patches\xboxrecomp-renderer.patch`), which asks for a replacement
  when it sends a texture to the graphics card.
- Both identify a texture by a checksum of its full-size level.
