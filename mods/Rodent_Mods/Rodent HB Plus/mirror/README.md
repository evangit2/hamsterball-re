# mirror (HB+)

One mirror ball: YOUR ball bumping any NPC ball marks it (stamp
BALLTYPE_MIRROR = 6, surviving any mesh). Every frame it flies toward
your position mirrored across one plane, forces only.

## Plane
mirror.txt in the game dir: first char X or Z (default X), re-read every
level. Plane runs through the origin (x -> -x, or z -> -z).
The mod never looks at any N:REFLECT object.

## Ports
- Listens to: sys.race_reset (forgets the mirror).
- Publishes: mirror.size (LEVEL note), mirror.set (PULSE bell).

## Install
Copy mirror.dll + mirror.txt into the loader's Mods folder / game dir.
Log: mirror.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
