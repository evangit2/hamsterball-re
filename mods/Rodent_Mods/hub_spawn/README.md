# hub_spawn v01 — RodentRacer hub-testing spawn mod (bass.dll proxy)

Swaps the native spawn to a `START(a,b)` S1 ref point, so the game spawns
the player ball there natively. For hub testing: set the pair, enter a
race, and the ball spawns on that start pad.

## Config — `hub_spawn.txt` (next to the DLL, in the game folder)

```
Number 1: 1
Number 2: 1
```

- Read fresh on each new board (edit mid-session: the next board picks it up).
- Tolerant parse: spaces stripped, ints parsed after the colon.
- Missing file: auto-created with `1,1` and treated as `1,1`.
- Target name is built as `START(<n1>,<n2>)`, matched case-sensitively
  against S1 ref-point names. If absent, the dash form `START<n1>-<n2>` is
  tried (live Warm-Up S1 uses `START1-1`, `START2-1`, `START2-2`).

## Behavior

- Tick hook at `0x46C1F1` (5-byte `5E 83 C4 08 C3` epilogue sig, verified
  before patching; safe skip on mismatch).
- Board resolve: `App(0x5341E0)+0x220` profile `+0x0C` board.
- Gates: fires only when pause flag (`board+0x874`) is 0 and quit flag
  (`App+0x159`) is 0.
- Primary (as early as possible, no ball needed — works even when the ball
  list is still empty): single S1 pass finds both `START(a,b)` and the
  native `START1-1` node; overwrites `START1-1`'s xyz with the target xyz
  EXACT (no lift). The game then spawns the ball there natively.
- Fallback (at most once per board): if the ball already spawned at the
  stale pre-swap location, one native teleport (`ball+0xC3C = 1`,
  dest `+0xC40/+0xC44/+0xC48` = target xyz EXACT). A ball already at the
  target, or rolling elsewhere, is left alone.
- Ball resolve for the fallback: first item of the `board+0x29D4`
  AthenaList (count `+0x04`, item array `+0x40C`), else `board+0x2DE0`
  double-deref (hub_return pattern).

## Log — `hub_spawn.log` (game folder)

- `=== HUB_SPAWN v01 LOADED (Number 1: a / Number 2: b) ===`
- `SWAP board=XXXXXXXX target=START(a,b) from=x,y,z to=x,y,z`
- `MISS board=XXXXXXXX target=START(a,b) reason=no-target|no-START1-1 avail=[START(...),...]`
- `TELEPORT board=XXXXXXXX target=START(a,b) bpos=x,y,z to=x,y,z`
  (fallback only, at most one per board)

## Build

```
i686-w64-mingw32-gcc -shared -o bass.dll hub_spawn.c -lwinmm \
  -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc \
  -Wl,--add-stdcall-alias -Wl,--kill-at -msse2 -mfpmath=sse
```

Verify exports: `i686-w64-mingw32-objdump -p bass.dll` must show plain
`BASS_*` names. No `bass.def` needed — all exports are defined in
`hub_spawn.c` (same as the `portal_mod` skeleton).

## Install

1. In the game folder, rename the original `bass.dll` to `bass_real.dll`.
2. Copy this `bass.dll` and `hub_spawn.txt` into the game folder.
3. Run the game; check `hub_spawn.log`.
