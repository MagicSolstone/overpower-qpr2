# Decompilation progress

Updated 2026-12-08 by `tools\progress.py`. Do not edit by hand.

## Game code

| Category | Progress | Bytes done | Functions | Bytes |
|---|---|---|---|---|
| **All game code** | `█░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.42% | 41 / 5,964 | 4,903 / 1,169,199 |
| Graphics | `█░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 4.38% | 27 / 194 | 3,631 / 82,814 |
| Audio | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 21 | 0 / 3,147 |
| Input | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 4 | 0 / 1,321 |
| Video | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 3 | 0 / 543 |
| Math | total not yet known | | 5 done | 508 done |
| Collision | total not yet known | | 3 done | 329 done |
| Physics | total not yet known | | 2 done | 211 done |
| Timing | total not yet known | | 1 done | 91 done |
| Strings | total not yet known | | 2 done | 80 done |
| Files | total not yet known | | 1 done | 53 done |
| Not sorted yet | `░░░░░░░░░░░░░░░░░░░░░░░░░░░░░░` | 0.00% | 0 / 5,728 | 0 / 1,080,102 |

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
| `0x000188B0` | `Game_WaitFrame` | Timing |
| `0x00019480` | `Box_Merge` | Math |
| `0x00019580` | `Box_AddSphere` | Math |
| `0x00023910` | `Body_AddTurning` | Physics |
| `0x0003FAA0` | `Float_Wrap` | Math |
| `0x0006CF00` | `Atv_JumpPush` | Physics |
| `0x000CE420` | `Vec3_Rotate` | Math |
| `0x000CE480` | `Vec3_InverseRotate` | Math |
| `0x000D2710` | `Collision_Open` | Collision |
| `0x000D3790` | `Collision_FindLeaves` | Collision |
| `0x000D37D0` | `Collision_RayCast` | Collision |
| `0x000E12E0` | `Str_Compare` | Strings |
| `0x000E1310` | `Str_Copy` | Strings |
| `0x000E3BD0` | `Gfx_OnSwap` | Graphics |
| `0x000E3C00` | `Gfx_GetSwapTimeLeft` | Graphics |
| `0x000E3C20` | `Gfx_SetState526C` | Graphics |
| `0x000E3C50` | `Gfx_SetTextureColorOp` | Graphics |
| `0x000E3C80` | `Gfx_SetStencilEnable` | Graphics |
| `0x000E3CA0` | `Gfx_SetStencilFunc` | Graphics |
| `0x000E3CD0` | `Gfx_SetStencilRef` | Graphics |
| `0x000E3D00` | `Gfx_SetStencilOps` | Graphics |
| `0x000E3F20` | `Gfx_Clear` | Graphics |
| `0x000E3F60` | `Gfx_SetViewportInset` | Graphics |
| `0x000E48A0` | `Gfx_SetPalette` | Graphics |
| `0x000E4C60` | `Gfx_EnableState5268` | Graphics |
| `0x000E4CA0` | `Gfx_DisableState5268` | Graphics |
| `0x000E4D80` | `Gfx_InstallSwapCallback` | Graphics |
| `0x000E6A00` | `Gfx_SetTexture` | Graphics |
| `0x000E73E0` | `Gfx_Blend_One_One` | Graphics |
| `0x000E74D0` | `Gfx_Blend_Zero_SrcAlpha` | Graphics |
| `0x000E75D0` | `Gfx_Blend_One_One_RevSubtract` | Graphics |
| `0x000E76C0` | `Gfx_Blend_SrcAlpha_One_RevSubtract` | Graphics |
| `0x000E77B0` | `Gfx_Blend_One_SrcAlpha` | Graphics |
| `0x000E78A0` | `Gfx_Blend_Zero_One` | Graphics |
| `0x000E7990` | `Gfx_Blend_Constant_InvConstant` | Graphics |
| `0x000E7A90` | `Gfx_Blend_Constant_One` | Graphics |
| `0x000E7B80` | `Gfx_Blend_DstAlpha_One` | Graphics |
| `0x000E7C70` | `Gfx_Blend_InvDstAlpha_One` | Graphics |
| `0x000E7D60` | `Gfx_Blend_SrcAlpha_One_AddSigned` | Graphics |
| `0x000F67C0` | `File_Exists` | Files |
| `0x0011B510` | `MeshPart_Draw` | Graphics |
