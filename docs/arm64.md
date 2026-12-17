# ARM64 build

The first step towards a native Android game. The game compiles for ARM64 and
runs on ARM64 Linux. **There is no Android app yet**, and no ARM64 download.

## What is known

Tested only under emulation (`qemu-user` on an x86-64 PC under WSL, software
Vulkan drawing):

- it compiles and links, with the Vulkan renderer;
- the intro, title screen, menus and a Dunes time trial run, driven by scripted
  pad input.

Not tested: speed, a real ARM GPU (texture formats in particular), sound by ear,
saves, custom tracks and large maps, and anything on a real ARM device.

## Building

On Ubuntu 24.04 x86-64, after a normal setup has produced the translated code in
`recomp/`:

```sh
sudo apt-get install gcc-aarch64-linux-gnu g++-aarch64-linux-gnu qemu-user-static debootstrap ninja-build cmake
sudo debootstrap --arch=arm64 --variant=minbase --components=main,universe noble /root/arm64root http://ports.ubuntu.com/ubuntu-ports
sudo chroot /root/arm64root apt-get update
sudo chroot /root/arm64root apt-get install --no-install-recommends libsdl2-dev libsdl2-image-dev libvulkan-dev glslang-dev spirv-tools libssl-dev libepoxy-dev libstdc++-13-dev pkg-config
cmake -S recomp -B build-arm64 -G Ninja -DCMAKE_TOOLCHAIN_FILE="$PWD/tools/arm64.cmake" -DCMAKE_BUILD_TYPE=Release
cmake --build build-arm64 --target qpr2_recomp
```

The result, `build-arm64/qpr2_recomp`, contains translated game code. Like every
build of this project it is for the person who owns the disc, never to share.

## What had to change

- `recomp/CMakeLists.txt` refused any Linux that was not x86-64.
- `src/render/capture.c` used the x86 checksum instruction; ARM64 has the same
  checksum (CRC32C) as its own instruction.

The other x86-only code met in the build already had a plain C fallback. Those
fallbacks are not optimised for ARM, which may matter for speed.

## Next

1. An Android app around the game: screen, controller, sound, saves. The
   runtime places the game's memory at fixed addresses, which Android may not
   allow as desktop Linux does; this is the biggest open risk.
2. Testing on a real device (Retroid Pocket 6).
3. Getting the game files and an exported mod setup onto the device.
