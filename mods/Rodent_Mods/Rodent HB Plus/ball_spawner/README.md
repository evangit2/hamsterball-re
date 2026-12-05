# ball_spawner (HamsterBus maker, HB+)

Standalone HB+ mod. Private memorized size + hardcoded 8 key.

## Does
- On bump.hit: reads the card; if index -1 with AI on, memorizes the size
  into its PRIVATE note (not on the board).
- sys.race_reset / level start / scene end: private note back to 0,
  forgets its ball.
- 8 / Numpad-8 DOWN: ball live -> instant despawn; else private note != 0
  -> spawn round(note x your size) 60u ahead at the frozen press angle,
  pinned while held (force accumulators only, fused walls), UP -> chase
  AI on + spawn.summoned ring (+ spawn.small_summoned when actual < 4).
- Gates: actual > 300 -> log + harmless crash; private note 0 -> silence.

## Ports
- Listens to: bump.hit + bump.index/size/ai notes, sys.race_reset.
- Publishes: spawn.summoned (PULSE, every release),
  spawn.small_summoned (PULSE, releases under size 4).
- Key is hardcoded (DIK 0x09 / 0x48); no key-sensor mod involved.

## Install
Copy ball_spawner.dll into the loader's Mods folder.
Log: ball_spawner.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
