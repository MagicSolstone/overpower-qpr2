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
   biggest open risk is whether Android allows the game's memory layout; the
   probe below answers that.
2. Testing on a real device (Retroid Pocket 6).
3. Getting the game files and an exported mod setup onto the device.

## Memory probe

The game does not need its memory at fixed addresses: the system chooses a
base and everything is placed relative to it. What it does need is to reserve
4 GB of addresses, map one memory file 29 times inside that, map a second one
twice, and carry on after a fault on the pages that stand in for hardware
registers. [`tools/android/memory_probe.c`](../tools/android/memory_probe.c)
does exactly that and nothing else.

```sh
aarch64-linux-gnu-gcc -O2 -static -o memory_probe tools/android/memory_probe.c
qemu-aarch64-static ./memory_probe
```

It passes on x86-64 Linux and on ARM64 under emulation, both on a WSL kernel.
That checks the probe, **not Android**: it has not run on any Android system.

### On Android

The same probe as an app, which shows its report on one screen. It needs the
Android NDK r27c, build tools 35 and platform 35 (from Google, under the
Android SDK license) and Java 17, on x86-64 Linux:

```sh
ANDROID_HOME=/root/android sh tools/android/build_probe.sh
```

This writes `dist/overpower-memory-probe.apk`, signed with a throwaway key.
Install it on a 64-bit ARM device (Android 8 or later), open it, and keep a
screenshot: the last line is `ALL OK` or `THE LAYOUT DOES NOT WORK HERE`.
