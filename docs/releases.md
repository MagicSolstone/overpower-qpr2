# Releases

Rewritten 2026-12-11. The earlier version of this page was a plan from 2026-12-08 and no longer
described what is done.

## What a release is

Four files, made on the developer's PC (a build server has no disc image) and uploaded to a GitHub
release by hand:

| File | Made by | Holds |
|---|---|---|
| `overpower-vX-setup.exe` | `tools\make_prebuilt.py` (Inno Setup, `installer\qpr2.iss`) | Windows installer |
| `overpower-vX-windows.zip` | `tools\make_prebuilt.py` | the same folder, unzip and run |
| `overpower-vX-linux-x86_64.AppImage` | `tools\make_linux_release.py`, in WSL | Linux, one file |
| `overpower-vX-linux-x86_64.tar.gz` | `tools\make_linux_release.py` | Linux, unpack and run |

Each holds the built program, its own Python, the launcher (`launcher.pyw`, Tk, one UI for both systems),
the map and vehicle tools, and the licences. The player adds their own disc image; setup unpacks it into a
local folder. Releases so far are prereleases titled "vX.Y.Z (test)".

Steps (a version `vX`):

1. On the PC: `git pull` in the build copy (`C:\qpr2build`, a clone without a user name in its path, because
   the program remembers where it was built), then `py -3 tools\setup_from_iso.py <disc image>` to build it.
2. `py -3 tools\make_prebuilt.py vX C:\qpr2build` makes the setup and zip in `dist\`.
3. The Linux build tree in WSL builds the AppImage and tar.gz with `tools\make_linux_release.py`.
4. Check the Windows build log for errors before publishing (a failed compile can still leave an old package).
5. Check no game files are inside: no `.iso .xbe .bog .rom .xiso` in the zip or tar.
6. `gh release create vX --prerelease --title "vX (test)" --notes "..." <the four files>`.

`.github\workflows\release.yml` is a separate, manual workflow that makes the build-it-yourself installer and
zip (no program inside); it is not the normal route.

## A Windows test build made on Linux (2026-12-22)

For trying a change on Windows when only a Linux machine is at hand. Releases up to 1.0.13 were made as above,
with Microsoft's compiler; the Windows files of 1.0.14 were made this way, after its last test build (17) was played on a Windows PC.

1. `apt install gcc-mingw-w64-x86-64-posix g++-mingw-w64-x86-64-posix`.
2. Build glslang 15.4.0 (with the SPIRV-Tools of its `known_good.json` and `-DENABLE_OPT=ON`) with `recomp/tools/mingw-w64-x86_64.cmake` as
   the toolchain.
3. Lay out a folder like the Vulkan SDK: `Include/vulkan`, `Include/glslang`, and `Lib/`: all of glslang's libraries joined into `glslang.lib`
   with the other names linked to it, and `vulkan-1.lib` made with `x86_64-w64-mingw32-dlltool -y` (a delay import library, so the
   game starts without Vulkan) from the names of the functions the renderer uses.
4. `VULKAN_SDK=<that folder> cmake -S recomp -B <build> -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=...` with `-static` for the linker, then
   build `qpr2_recomp`. `src/mingw_compat.h` and `.c` hold what MinGW's libraries lack.
5. `python3 tools/make_windows_test.py <version> <the exe> <an earlier release's windows.zip> <folder>` makes the folder and the zip;
   Inno Setup under Wine compiles `installer/qpr2.iss` from it (`/DPrebuilt`, as in `make_prebuilt.py`).

Tried under Wine 9 for test 16: it starts and goes as far as 1.0.13 does there without a disc's files, the renderer draws a made-up scene
in full, and the setup replaces an installed 1.0.13 and leaves its game files and maps. No race can be run there. Wine
needs an almost empty environment (`env -i`) here.

## What is in a release, and the open question

Game files are never included. The program is the game's own code translated to C (the recomp, by
HawKDesigns, plus our patches and `src\decomp\`), so the ready-made download contains code derived from the
game. Some recompilation projects do this; some ship only a build-it-yourself package. Not legal advice. The
choice also concerns HawKDesigns, whose recomp this builds on. **Decided 2026-12-11:** the owner accepts the risk and ships the translated
program (as now), and the repository goes public. The build-it-yourself route stays available (`tools\make_release.py`,
slower first install, needs compilers).

## Platforms

| Target | State |
|---|---|
| Windows | In releases. Direct3D 11 or our Vulkan renderer, chosen in the launcher |
| Linux x86-64 | In releases (AppImage, tar.gz), Vulkan renderer. The launcher and setup work the same as on Windows |
| Steam Deck | Not tried separately; it runs the Linux build in principle |
| Android | No app yet. The game compiles for ARM64 ([arm64.md](arm64.md)); still needs the app, touch or pad input and a way to import disc files |

Never ship `recomp\launcher\.ui-profile` (a browser profile).
