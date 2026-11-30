# size_carry (v02 — ball-size permanence carrier)

If the ball finishes a level shrunken (or grown), the next race starts
at that same size instead of the default. Quitting or resetting a
level reverts to normal.

## How it works

- One global float: the carried radius. One arm latch: set only by a
  goal edge, consumed by the next restore.
- **Live tick**: snapshot `ball+0x284` every tick (sane 1–100).
- **Goal edge** (`board+0xCD0` 0→1): arms the carry. Logs `SAVE`.
- **New board**: armed → `RESTORE` + consume. Unarmed + stale value →
  `REVERT` + clear (quit/reset/replay path, size stays normal).
- **BACK-match hook** (`0x42E621`, verify-or-skip, paused-gated):
  quitting from the pause menu disarms + clears immediately.
- **Menu-dwell backstop** (90s continuous board-absent): clears stale
  carries from results→menu→race transits.
- **Respawn edge** (death 1→0): re-arms restore, since respawn resets
  size to default.

## Proven on rig 2026-11-29/30 (tournament Warm-Up)

- v01: wrote `13.0` (was `26.0`), forced goal → `SAVE radius=13.00`;
  new board → `RESTORE radius=13.00`, memory read back `13.0`.
  Screenshot at 13.0 shows a visibly small ball; render follows the
  radius field (same field `half_size_all` patches at spawn).
- v02: seeded `13.0`, ABORT RACE → confirm → NEXT UP → PLAY:
  new board, radius `26.0`, log `REVERT quit/reset (size back to
  normal)`. Quit path verified end-to-end.
- `HOOK: BACK-match installed` (bytes `68 BC 08 00 00` verified).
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
