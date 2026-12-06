# twin_host (HB+)

Boots a SECOND live level (board B) beside the native one (board A).

## Flow
- Trigger: mirror.set bell (the twin is marked in A).
- Handoff: the marked NPC in A is unmarked (tag cleared, index back to
  -1); B's own spawned player ball is stamped BALLTYPE_MIRROR.
- Per tick: BTT pair swapped aside, Scene_Update(B), pair restored (B's
  ghost snapshots are discarded, A's are protected); B's twin gets A's
  P1 input with the mirror plane axis negated (plane from mirror.txt).
- Merge: A's race index equals B's (you warped into B's level), or scene
  / level change: teardown B with exactly one vtable[0x40] call.
- Ghost: ignored for B by design.

## World
twinworlds.txt in the game dir: `level=<name>` (same names as WARP:
warm-up, neon, glass ... or level1..15). Missing/bad = B never boots.

## Ports
- Listens to: mirror.set (boot B), sys.race_reset (merge/teardown).
- Publishes: twin.hosted (LEVEL 1/0 — mirror mod stands down while 1).

## Render
Split-screen bottom-half B is wired (verified trace): SetViewport(gfx,0,1), Z-clear still pending — expect smear until the clear lands.
layout + Render arity + viewport convention). Logic is fully working
before that; B runs blind until the draw path is wired.

## Install
Copy twin_host.dll into the loader's Mods folder + twinworlds.txt.
Log: twin_host.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
