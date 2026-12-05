# signal_mapper (HamsterBus v1 broker, HB+)

Standalone HB+ mod. Depends on nothing but the game + loader.

## Does
- Creates (or opens) the shared bus block on Initialize.
- Forwards wiring.txt routes every 50ms (LEVEL copy + PULSE edge-forward,
  one source to many destinations).
- Rings sys.race_reset whenever the scene pointer changes; reloads
  wiring.txt on every change.
- No game behavior of its own.

## Ports
- Reads: wiring.txt (game dir; missing = idle, broadcast still works).
- Publishes: sys.race_reset (PULSE, broadcast — no route needed).

## Install
Copy signal_mapper.dll into the loader's Mods folder. Optional wiring.txt
next to Hamsterball.exe. Log: signal_mapper.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
Requires hambus.h + nocrt.* + hbplus_api.h next to the source.
