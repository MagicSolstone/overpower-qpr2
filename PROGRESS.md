# Decompilation progress

Updated 2026-12-07 by `tools\progress.py`. Do not edit by hand.

## Game code

| Category | Progress | Bytes done | Functions | Bytes |
|---|---|---|---|---|
| **All game code** | `█░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.05% | 7 / 5,964 | 588 / 1,169,199 |
| Graphics | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 188 | 0 / 82,577 |
| Audio | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 21 | 0 / 3,147 |
| Input | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 4 | 0 / 1,321 |
| Video | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 3 | 0 / 543 |
| Math | total not yet known | | 5 done | 508 done |
| Strings | total not yet known | | 2 done | 80 done |
| Not sorted yet | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 5,741 | 0 / 1,081,023 |

Categories are a first sort by which Microsoft library a function calls. Riders,
ATVs, physics, maps, AI and menus are inside "Not sorted yet" until identified.

## Graphics interface identified

64 of 64 Microsoft graphics functions the game calls are named in
[symbols/graphics.csv](symbols/graphics.csv). Naming is not decompiling, so
they do not count above.

## Microsoft code (not part of the goal)

| Category | Progress | Bytes done | Functions | Bytes |
|---|---|---|---|---|
| C runtime and system (by address, likely) | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 1,495 | 0 / 90,203 |
| D3D | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 239 | 0 / 58,386 |
| D3DX | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 420 | 0 / 104,931 |
| XGRPH | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 80 | 0 / 16,340 |
| DSOUND | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 468 | 0 / 44,413 |
| XMV | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 66 | 0 / 134,368 |
| XPP | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 229 | 0 / 30,368 |

## Decompiled functions

| Address | Name | Category |
|---|---|---|
| `0x00019480` | `Box_Merge` | Math |
| `0x00019580` | `Box_AddSphere` | Math |
| `0x0003FAA0` | `Float_Wrap` | Math |
| `0x000CE420` | `Vec3_Rotate` | Math |
| `0x000CE480` | `Vec3_InverseRotate` | Math |
| `0x000E12E0` | `Str_Compare` | Strings |
| `0x000E1310` | `Str_Copy` | Strings |
