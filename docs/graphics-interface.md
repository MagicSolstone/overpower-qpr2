# How the game talks to the graphics library

Identified 2026-12-07 on the target build. Names are in
[symbols/graphics.csv](../symbols/graphics.csv): 64 functions (58 `D3D`, 3
`D3DX`, 3 `XGRPH`).

## How the names were found

From what each function does in the disassembly: the graphics-chip commands it
writes, its arguments, the error codes it returns and how the game calls it. No
Microsoft symbols or signature database were used.

`tools\check_symbols.py` checks that every function the game calls is listed, and
that argument counts and listed GPU commands match the code. It does not prove a
name is right. `medium` entries rest on weaker evidence. A hooked run
(2026-12-07, see [renderer.md](renderer.md)) saw the game call 59 of them; that
shows they are used, not that each name is right.

```powershell
py -3 tools\check_symbols.py
```

To read a function yourself (output is game-derived; do not commit it):

```powershell
py -3 tools\xbe_disasm.py 001A02B0
```

## The 64 functions are not the whole interface

A replacement renderer must also handle these:

- **Direct state writes.** 99 game functions write 443 times to 39 addresses
  inside the library's data (`0x001A2EA0` to `0x001A5294`), bypassing any
  function. These are likely inlined render-state and texture-state setters.
  `0x001A50F0` appears to be the library's "state changed" flags.
- **Raw GPU commands.** `D3DDevice_SetRenderState_Simple` takes a GPU command
  number, not a Direct3D state number.
- **Custom calling conventions.** Some take arguments in `ecx`/`edx`.
- **Shaders.** Vertex shader programs and pixel shader (register combiner)
  definitions are Xbox-specific and need translating.

## The game's own graphics layer

Thin wrappers around the library that skip a change when the game's cached copy
already matches. Decompiled so far, in `src\decomp\`:

| File | Contents |
|---|---|
| `gfx.h` | Names for the cached globals and library state slots |
| `gfx_state.c` | Stencil, texture, palette, clear, viewport and swap functions |
| `gfx_blend.c` | 11 blend presets, originally near-identical copies |
| `d3d.h` | Library functions this code calls: the seam for a native renderer |

`State5268` and `State526C` are named by address because their meaning is not yet
known.

Still to do: drawing, vertex shader constants, and the larger functions such as
`0x000E5430`, `0x000E80F0` and `0x000E8FC0`.

## Clue for frame timing

The game registers a swap callback, `Gfx_OnSwap` (`0x000E3BD0`). It records two
timing fields and adds the missed vertical blank count to a counter at
`0x001CF198`. The library calls it from `0x0019B569`.

On 2026-12-07 the game installed the callback, but it was not called in a
90-second menu run or in a played race. Likely the recomp never reaches that
library path (not confirmed). Both runs used the same 9 of these 26 functions;
the other 17 are tested only against the original code.
