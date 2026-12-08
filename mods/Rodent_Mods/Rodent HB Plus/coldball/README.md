# Coldball (HB+ v3)

A custom badball variant. Add S1 ref points named `COLDBALL` (plus
`COLDBALL1`..`COLDBALL9` for more than one) to any level — each spawns a
badball with native chase AI that behaves cold.

## Behavior

- Chases you like a normal 8-ball (loader `CreateBadBall`, chase range
  huge), capped at `COLDBALL_MAXSPEED` (45.0, ~0.75x) by an order-safe
  per-frame trim — it only ever slows, never compounds.
- Touch (edge-triggered + 60-tick no-retouch window so it can't softlock):
  writes `temp.chill=1` (instant max-chill, pinned while frozen) and
  `temp.freeze=2` on the HamsterBus, saves its CHASE range to 0 so it
  retreats to its HOME, restores on thaw.
- Aura: within 200u it drives `temp.cool = 1-dist/200` (slow chill gain);
  writes 0 once on exit so it never stomps other drivers.
- Look: the ice preset (pale diffuse + cold-blue emission) stamped on the
  ball, no shared state touched.

## Requires

- `temp_mod` (same `Mods/` folder) for freeze/chill to do anything.
  Without it the coldball still chases, retreats, and looks icy.
- A level with `COLDBALL` S1 refs. Position = spawn + HOME.

## Tuning

- `COLDBALL_MAXSPEED` in `coldball.cpp` (default 45.0). The log prints
  `native maxspeed100` measured from real badballs — report it and the
  cap gets set exactly.
- `AURA_RADIUS`, `FREEZE_SECS`, `RETOUCH_COOLDOWN` are `#define`s.

## Log

`coldball.log` next to the DLL: INIT, per-board resets, SPAWN lines with
spawn xyz, TOUCH/THAW edges, coldball-gone notes.

## Build

`build.sh` (MinGW, 17-entry vtable, nocrt — same recipe as size_carry).
Ship: `coldball.dll` + `README.md`.
