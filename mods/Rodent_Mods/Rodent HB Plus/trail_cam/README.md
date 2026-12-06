# trail_cam

Camera follows the ball's ghost — locus flow with no locus object.

## What it does

Without a CAMERALOCUS the camera is glued to the ball. This mod makes it
chase a smoothed ghost instead, with the native locus constants copied
from the binary (follow 0.05/frame, snap within 1.0): about a third of a
second of lag, the locus feel reproduced exactly.

## How

- 5-byte hook at Scene_SetCamera entry (verify-or-skip prologue). The
  cave keeps one smoothed triple per live board, advances it toward the
  live ball each draw, and slams the camera target with the ghost.
- The game's own chase keeps running underneath — never disabled.
- Skips: paused, level-load snap, dead balls, `cam.trail` = 0.
- Reseeds the ghost on jumps over 700 (spawn / warp / load).

## Bus notes (LEVEL)

- `cam.rate` — follow per frame, default 0.05 (the locus number)
- `cam.snap` — snap distance, default 1.0 (the locus number)
- `cam.trail` — 1 on, 0 off (native glued camera)

## Log

`trail_cam.log`: INIT line, hook installed / skipped lines, level starts.
