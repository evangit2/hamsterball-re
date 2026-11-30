# size_carry (v03 — ball-size permanence carrier)

If the ball finishes a level shrunken (or grown), the next race starts
at that same size instead of the default. Save-at-win, restore-at-spawn.

## How it works

- One global float: the carried radius (`0` = nothing carried yet).
- **Goal edge** (`board+0xCD0` 0→1): snapshots `ball+0x284`
  (sanity-checked 1–100). Logs `SAVE radius=…` to `size_carry.log`
  + `size_carry.txt`.
- **New board** (board ptr change): on the first live tick, writes the
  saved radius back. Logs `RESTORE radius=…`.
- **Respawn edge** (death 1→0): re-arms restore, since respawn resets
  size to default.
- Per-board flags reset on board change; the carried float never does.

Future: the warp mod will snapshot the size at warp time into this
same float, so warped balls carry too. Quit/reset reverts deliberately
out of scope — kept simple.

## Proven on rig (tournament Warm-Up)

- Wrote `13.0` to `ball+0x284` (was `26.0`), forced goal → log + txt:
  `SAVE radius=13.00`. New board → `RESTORE radius=13.00`,
  memory read back `13.0`.
- Screenshot at 13.0 shows a visibly small ball on the track;
  render follows the radius field (same field `half_size_all`
  patches at spawn).
- Crash-tested via hbtestd `test_dll_mod`: OK, no crash.

## Files

- `size_carry.c` — full source (single file, BASS proxy)
- `bass.dll` — compiled mod (rename target's bass.dll to bass_real.dll first)
- `size_carry.log` / `size_carry.txt` — auto-created next to the DLL

## Notes

- Grows work the same as shrinks (any 1–100 value carries).
- Pause (`board+0x874`), quit (`App+0x159`) gated; death-gated.
- RE notes: pause selection is shared menu slot16 `0x42E5C0`
  (vtable `0x4D4128`); RESUME/BACK/OP string-matched, ABORT/QUIT/
  RESTART dispatch per-item via vtable (no string refs in `.text`).
