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
name is right. `medium` entries rest on weaker evidence. None has been confirmed
by running the game with a hook on it.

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

## Clue for frame timing

The game registers a swap callback at `0x000E3BD0`. It records two timing fields
and adds the missed vertical blank count to a counter at `0x001CF198`. This is a
starting point for running above 60 fps at normal speed.
