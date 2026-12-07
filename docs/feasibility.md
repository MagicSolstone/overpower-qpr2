# Feasibility: decompiling QPR2 and drawing natively

Assessed 2026-12-07 on the USA disc. Static analysis only unless noted.

## Verdict

Feasible, and unusually favourable on the graphics side. Replace the game piece
by piece inside the working recomp. Do the graphics boundary and the frame
timing first; a complete decomp is a long-term result, not a prerequisite.

## Size

| Section | Functions | Notes |
|---|---|---|
| `.text` | 7,428 (1.23 MB) | Game and engine, plus the C runtime and Xbox system library code linked into it |
| `D3D`, `D3DX`, `XGRPH` | 739 | Microsoft graphics libraries |
| `DSOUND`, `XMV`, `XPP` | 763 | Microsoft audio, video, USB |

About 69% of `.text` functions are under 128 bytes. The 547 functions over 512
bytes hold nearly half the code. Function counts come from automatic discovery
and are approximate.

## What helps

- **`ATV.exe` on the disc** is the linker output from 2002-12-18. After rebasing,
  the first 64 KB of `.text` aligns 98% with the retail code and `D3D` matches
  byte for byte at the same offsets. It keeps a relocation table (40,911
  entries) that tells pointers from numbers. The recomp's author already uses it.
- **Direct calls can be replaced.** The lifter's `--manual-functions` option
  routes them to hand-written code; the recomp uses it for 10 functions.
- Libraries are identified: XDK 5120 (from the `.XBLD` section of `ATV.exe`).

## What does not

- No symbols, class type names or source file paths survive in either executable.
- The graphics library is `D3D8LTCG`: link-time code generation gives functions
  custom register calling conventions, so each replacement needs its own adapter.

## Graphics boundary

| | |
|---|---|
| Distinct `D3D` functions called from `.text` | 58 |
| Call sites | 578 |
| `.text` functions calling graphics libraries | 189 (81 KB) |
| `D3DX` / `XGRPH` functions called | 3 / 3 |

A simple scan found no game code building graphics-chip commands itself and no
direct access to the library's globals. The scan only recognises constant
command headers and absolute addresses, so treat this as likely, not proven.
Indirect calls into `D3D` were not counted.

XboxRecomp ships a D3D8-to-D3D11 layer (`third_party\xboxrecomp\src\d3d`). It is
described around COM vtable calls, while this game calls the library directly.
Its shader and combiner code may be reusable. Its coverage of what QPR2 needs
has not been checked.

## Rough effort

Low-confidence estimates, in evening sessions with AI help.

| Work | Estimate |
|---|---|
| Name the 58 graphics functions and their arguments | 3-8 sessions |
| First race drawn natively, with visible errors | 20-50 sessions |
| Native drawing matching the original | Several months more |
| Frame timing independent of frame rate | Unknown until the update loop is read |
| Readable source for the whole game | Hundreds of sessions, likely over a year |

## Before committing

The first FPS profile was taken on a build missing the recomp's build-specific
fixes. The repeat on the fixed build (2026-12-07, see
[ROADMAP.md](../ROADMAP.md)) points the same way: graphics emulation is what
misses 60 fps. Native drawing is also the expected route to 120+.

## Order

1. Replay and re-profile the fixed build (done).
2. Name the graphics functions. Needed for any renderer work, and real decomp.
3. Replace one small function with readable C and verify it in game (done).
4. Read the frame update loop and size the timing work.
5. Native renderer behind a switch, so the current one stays available.
