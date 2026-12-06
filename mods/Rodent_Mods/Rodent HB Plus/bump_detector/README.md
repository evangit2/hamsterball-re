# bump_detector (HamsterBus bumper, HB+)

Standalone HB+ mod. Reports YOUR ball bumping anything else.

## Does
- onBallBump: if either side is a player ball (index 0-3), publishes the
  OTHER ball's card and rings once. Otherwise silent.

## Ports
- Publishes: bump.index (LEVEL note: other ball's index),
  bump.size (LEVEL note: other ball's radius),
  bump.ai (LEVEL note: 1 if ball+0xC74 set, else 0 — normal 8-ball vs chrome),
  bump.type (LEVEL note: shared type index 0-6, stamp wins over looks),
  bump.hit (PULSE bell, rung after the notes are written).
- Listens to: nothing.

## Install
Copy bump_detector.dll into the loader's Mods folder.
Log: bump_detector.log, throttled (first bump + one line per 2s).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
