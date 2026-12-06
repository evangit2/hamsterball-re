# mirror (HB+)

One twin ball: YOUR ball bumping any NPC ball turns it into a SECOND
PLAYER 1 (index set to 0 beside the real P1, stamped BALLTYPE_MIRROR = 6
so the two are still telling apart). Every frame the twin receives P1's
exact force input with one plane axis negated — same physics, mirrored
drive. A newer touch replaces the old twin; touches involving the twin
never mark.

## Plane
mirror.txt in the game dir: first char X or Z (default X), re-read every
level. Plane runs through the origin (x -> -x, or z -> -z).
The mod never looks at any N:REFLECT object.

## Ports
- Listens to: sys.race_reset (forgets the twin).
- Publishes: mirror.size (LEVEL note), mirror.set (PULSE bell).

## Install
Copy mirror.dll + mirror.txt into the loader's Mods folder / game dir.
Log: mirror.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
