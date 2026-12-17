# Overpower Racing

*A native, moddable ATV: Quad Power Racing 2 for your own disc.*

ATV Quad Power Racing 2 on PC

An unofficial fan project that lets you play the Xbox game **ATV: Quad Power Racing 2** natively on
**Windows and Linux**, with a modern renderer, higher resolutions, widescreen, split screen and
controller settings. The **Studio** for making mods is in beta.

**This project contains no game.** You need your own disc image (ISO) of the North American Xbox
release. The game's art, sound, music and tracks come from your disc and never leave your PC. Please do
not share what the setup builds from it.

## Play it

1. Download the latest release for your system from the **Releases** page:
   - **Windows:** `overpower-…-setup.exe` (installer) or `overpower-…-windows.zip` (unpack somewhere with a short
     path, then run `start.cmd`). Windows may warn about an unknown publisher: the file is not signed.
   - **Linux:** `overpower-…-linux-x86_64.AppImage`, or the `.tar.gz` (unpack, then run `./qpr2`). You need
     glibc 2.39 or newer (Ubuntu 24.04, Fedora 40 and similar), a Vulkan driver, and for the `.tar.gz`
     `python3-tk` (`sudo apt install python3-tk`).
2. Start **Overpower Racing**. In the launcher, open **Game files**, choose your disc image and press **Set up**.
3. Press **Play**.

The first start can stutter for a short while. About 3 to 5 GB of free space is needed.
Your game files, settings and saves stay on your PC: inside the game's folder on Windows, in
`~/.local/share/qpr2` on Linux. To move your mods, save and records to another of your computers, use
**Export all** and **Import all** on the launcher's Mods tab.

For split screen, plug in every controller before pressing Play.

## What you get

- Runs at the console's 60 frames a second; 120 and 144 are available but experimental.
- Resolution up to 5× the original, widescreen (16:9), and a longer view distance.
- Texture sharpness (anisotropic filtering), edge smoothing (FXAA), sharpening and optional effects
  (haze, glow, colour grading, richer sky). Each is explained in the launcher.
- New sound mixer, volume sliders, button pictures for Xbox, PlayStation or Nintendo pads.
- Controller deadzone, steering feel and trigger settings; button remapping (Pads page); keyboard play.
- Optional **mods**, made with the built-in **Studio** (beta; the launcher's Map editor button opens it in
  your web browser; it runs only on your PC): your own maps (large ones too), vehicle changes and paint,
  new riders, your own songs and sound clips, and a Library for your models and pictures. Wheels and vehicle parts can
  be downloaded for Blender as a starting point.

## If something goes wrong

- Use **Save a report** on the launcher's Game files page (or `./qpr2 report` on Linux). It saves a file you can send with your
  question. It lists your graphics card and the game's log, not your files.
- Linux: if the window stays black, try **System → Window system → X11**.
- If it will not start, try the Direct3D 11 renderer on Windows (Graphics → Renderer).

## Status

Tested most on Linux and on one Windows PC. Not yet tested widely: several real controllers at once,
other graphics cards, and the vehicle and animation editors, which still need work. Bug reports and
test results are welcome. Known problems are in the [release notes](docs/release-notes.md).

## Credits and licence

This project builds on **HawKDesigns' qpr2-recomp** and the **XboxRecomp** runtime
(sp00nz and contributors), and uses parts that come from the **xemu** project. See
the `ATTRIBUTION.md` file in the download for every credit and licence.
Our own code is under the [MIT licence](LICENSE); that licence does not cover the game or anyone
else's code. Code we include from others (the audio decoders) is listed in [THIRD-PARTY.md](THIRD-PARTY.md).

ATV: Quad Power Racing 2 was made by Climax Brighton and published by Acclaim Entertainment. This
project is not affiliated with or endorsed by them, Microsoft, or any rights holder.

Developers: see [docs/DEVELOPING.md](docs/DEVELOPING.md) and the other notes in [docs](docs).

## Credits

Built on the static recompilation of the game by HawKDesigns (`qpr2-recomp`). This project is not affiliated with
or endorsed by the game's makers or rights holders.
