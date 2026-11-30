# size_carry (v07 — one-shot ball-size permanence carrier)

If the ball finishes a level shrunken (or grown), the next race starts
at that same size instead of the default. Save-at-win, restore-at-spawn.

## How it works

- One global float: the carried radius (`0` = nothing carried yet).
- **Goal edge** (`board+0xCD0` 0→1): snapshots `ball+0x284`
  (sanity-checked 1–100). Logs `SAVE radius=…` to `size_carry.log`
  + `size_carry.txt`.
- **New board** (board ptr change): on the first live tick, writes the
  saved radius back **plus the matching speed multiplier** (`ball+0x188`:
  2.5 when small, 5.0 otherwise — the same pairing the game's own
  shrink/grow uses). Logs `RESTORE radius=… speed=…`.
- The save is single-use: the next level start writes it back and
  **clears it**. With nothing saved the mod does nothing — respawns
  and mid-race size run on game logic only.
- Per-board flags reset on board change.
- SAVE source is the N:GOAL touch event itself (DCE hook `0x40C5D0`,
  8B JMP + trampoline, portal_mod pattern) — the same name the game's
  own goal dispatch compares before setting `board+0xCD0`. Touch-proven,
  so no flag polling and no spawn gating needed.

Future: the warp mod writes the current size into the same slot at
warp time; the next start consumes it the same way.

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
