# How a race picture is made, and what is still unknown

Started 2026-12-11, to find out why 120/144 fps flickers the sky and far riders while the game is held at 60
steps a second. Only what has been measured is listed as fact.

## What is known

- The game builds each picture as GPU commands (draws with a vertex stream, vertex-shader constants, textures).
  Our runtime captures them (`CaptureFrame`); `src\render\smooth.c` pairs each draw with one of the game frame
  before, and blends constants (placing matrices) and, for skinned shapes, vertex data.
- Racer world positions change on every game frame at any distance (`QPR2_ANIM_LOG`, see animation-format.md).
- Rider poses are stepped by the animation manager (`0x72450`, `0x209B0`, `0xEBA30`); far riders stepped at half
  rate or not at all in the original. Time is now caught up (`Character_QueryAnimUpdate`).
- At 144 fps the pictures are made at monotonic positions inside each game frame, are shown in order on the
  window's two images, and the blend itself looks steady in saved pictures. The Effects passes are not the cause.
- In a main picture about 4% of draws have no partner (mostly small 3 to 36 vertex pieces), and most skinned shape
  draws have no vertex data to blend ("no data").

## Not known (next experiments)

1. Which draws are the sky: the first draws logged in a race were small objects, not a dome. Find the sky draw
   (large, depth write off, drawn first or last) and log its constants over 60 game frames.
2. Whether a rider's shape vertex data changes every game frame or only when its skeleton steps (the `[SHAPES]`
   line: `still`, `moving`, `same`, `far`, `none`). With `QPR2_SMOOTH_LOG=5` it is printed for 60 game frames of
   every 30 s once a race has more than 300 draws.
3. Whether the game places far riders and the sky from a camera of the previous game frame (one frame behind the
   rest), which the smoother would then blend against the wrong camera.

If 2 or 3 is true, the clean fix is in the game's scene submission (blend the object and camera transforms
before drawing), not in matching draws afterwards.
