# level_warp (HB+)

HB+ port of the _DONE bass-proxy warp_mod v8. The original stays as is.

## Does
- Scans Section-1 nodes for WARP(name); walking within ~25u runs
  RUMBLE -> FLASH -> HOLD -> FADE -> LOAD -> REVEAL, then loads the race
  via App_StartPracticeRace with tournament score/time carry-over.
- Ball color fades to WHITE (was electric blue in v8) + the white screen
  flash, music fade-out/in, pause block, race-timer freeze caves.
- Timeout mid-warp aborts cleanly and lets the game handle it.

## Ports
- Listens to: nothing (proximity to WARP nodes is its input).
- Publishes: sys.warp_dest (LEVEL note, 1-based race index) then rings
  sys.warp (PULSE) right after the new level loads.

## Install
Copy level_warp.dll into the loader's Mods folder.
Log: level_warp.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
