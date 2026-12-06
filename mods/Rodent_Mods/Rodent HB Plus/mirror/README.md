# mirror (HB+)

One twin ball: YOUR ball bumping any NPC ball turns it into a SECOND
PLAYER 1 (index set to 0 beside the real P1, stamped BALLTYPE_MIRROR = 6
so the two are still telling apart). Every frame the twin gets P1's
exact force input with one plane axis negated — same physics, mirrored
drive. A newer touch replaces the old twin; twin touches never mark,
but twin bumps still file cards (re-arming the maker).

## Twin by scan
Whoever carries tag 6 in A's lists is the twin — this survives body
moves between levels (the host moves balls; the mirror follows the tag,
not a saved pointer). mirror.live (LEVEL 1/0) says whether one is up.

## Hosted mode
While twin.hosted is up (split across two levels), the twin in A is
driven from the host's twin.p1x/y/z notes, and touches don't mark.
Unhosted, it drives from the live P1 ball directly.

## Plane
mirror.txt in the game dir: first char X or Z (default X), re-read every
level. Plane runs through the origin (x -> -x, or z -> -z).
The mod never looks at any N:REFLECT object.

## Ports
- Listens to: sys.race_reset (forgets), twin.hosted, twin.p1x/y/z.
- Publishes: mirror.size (LEVEL note), mirror.set (PULSE bell),
  mirror.live (LEVEL 1/0).

## Install
Copy mirror.dll + mirror.txt into the loader's Mods folder / game dir.
Log: mirror.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
