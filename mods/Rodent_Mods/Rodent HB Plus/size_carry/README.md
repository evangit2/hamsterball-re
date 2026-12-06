# size_carry (HB+ port of v07)

HB+ port of the bass-proxy size_carry v07 (`mods/Rodent_Mods/_WIP size_carry`).
The original stays as is.

## Does
- If the ball finishes a level shrunken (or grown), the next race starts
  at that same size instead of the default. Save-at-win, restore-at-spawn.
- Goal edge (`board+0xCD0` 0→1) snapshots `ball+0x284` (1–100 checked),
  writes the `size.radius` sticky note, then rings the `size.ready`
  doorbell. New board: first live tick writes the note back plus the
  matching speed (`ball+0x188`: 2.5 when small, 5.0 otherwise), then sets
  the note to 0 (single-use). Nothing saved = mod does nothing.
- No frame hook, no dispatcher detour, no `.text` patches at all — pure
  `onGameUpdate` polling. Pause (`board+0x874`) and quit (`App+0x159`) gated.

## Ports
- Listens to: `sys.race_reset` (drops per-race latches), `sys.warp`
  (re-arms restore for the incoming board).
- Publishes: `size.radius` (LEVEL note, carried radius, 0 = none pending),
  `size.ready` (PULSE bell, rung after the note is written).
- Persistence is free: save_keeper copies every non-`sys.*` note to
  savegame.txt, so the carry survives reboots with no file code here.
- Future: the warp mod writes the current size into `size.radius` at warp
  time; the next start consumes it the same way.

## Install
Copy size_carry.dll into the loader's Mods folder.
Log: size_carry.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
