# twin_host (HB+)

Moves balls between two live levels (boards A + B).

## Flow
- Both balls start in A. On sys.warp_out (level_warp defers while the
  twin lives): the traveler leaves its level, the other ball stays put.
- No B: SPLIT — boot dest as B, move traveler A->B (B's native vessel
  reused, else the object is transplanted). Camera A follows the stayer.
- B live, dest == other's race: JOIN — traveler moves into the other's
  board (minted via the game API into A, vessel/transplant into B).
  An emptied B is torn down: single view again.
- B live, third level: boot new, move traveler, retire old B.
- Per tick: Scene_Update(B) with the ghost pointers parked aside (ghost
  ignored for B, A's protected); P1 input published as twin.p1x/y/z;
  the twin (tag 6, wherever it lives) gets P1's exact input, unchanged.
- Draw: B right-half (A left), fullscreen when A holds no ball. Z-clear still
  pending: expect smear where the worlds overlap.
- Finish while split: B is torn down at scene end, native flow continues
  in A. A finish inside B is logged but not scored (known edge).

## Ports
- Listens to: sys.warp_out + sys.warp_dest + sys.warp_tag, sys.race_reset.
- Publishes: twin.hosted (LEVEL 1/0), twin.p1x/y/z (LEVEL notes).

## Install
Copy twin_host.dll into the loader's Mods folder. Log: twin_host.log.

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
