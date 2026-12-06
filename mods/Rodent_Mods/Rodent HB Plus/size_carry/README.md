# size_carry (HB+ port of v07)

HB+ port of the bass-proxy size_carry v07 (`mods/Rodent_Mods/_WIP size_carry`).
The original stays as is.

## Does
- Remembers two things across levels: ball size (`size.radius` note) and
  whether the lights were off (`lights.off` note, 1/0).
- Save triggers (either one memorizes): the loader's N:GOAL touch report
  (exact touching ball — with two balls live the finisher's size wins),
  the board's own "you finished" flag edge (`board+0xCD0` 0→1, fallback),
  or `sys.warp` (a warp just loaded a new level: the previous board's last
  seen size is committed). No doorbells rung by this mod.
- Level build: the first live tick writes the carried size back plus the
  matching speed (`ball+0x188`: 2.5 when small, 5.0 otherwise), then sets
  the note to 0 (single-use). If `lights.off` is 1, the new board's light
  (`board+0x436C` +0x88, player 0) is switched off too. Nothing saved =
  mod does nothing.
- Touches recorded after the results screen is already up are stale and
  stay silent. No `.text` patches at all — pure `onGameUpdate` polling.
  Pause (`board+0x874`) and quit (`App+0x159`) gated.

## Ports
- Listens to: `sys.race_reset` (drops per-race latches), `sys.warp`
  (commits the previous board's stashed size), N:GOAL (loader touch report,
  exact-ball identity for the two-ball case).
- Publishes: `size.radius` (LEVEL note, carried radius, 0 = none pending),
  `lights.off` (LEVEL note, 1 = lights were off).
- Persistence is free: save_keeper copies every non-`sys.*` note to
  savegame.txt, so the carry survives reboots with no file code here.

## Install
Copy size_carry.dll into the loader's Mods folder.
Log: size_carry.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
