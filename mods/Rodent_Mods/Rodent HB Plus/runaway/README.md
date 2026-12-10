# Runaway (HB+ v3) — a foundry brain: the ball that flees you.

This mod holds no spawner, no S1 scan, no looks. It hands one tick
function to BadballFoundry (`Foundry_RegisterBrain`, tag `0x80`) and the
foundry calls it once per live RUNAWAY ball per tick. Motion: XZ-plane
flee — nudge velocity away from the player, clamp total speed so the
nudge can never compound. Plus `runaway.near` = 1-dist/300 while close
(single 0 on exit, per ball).

## Install

HB+ v3 loader, `Mods/` folder:

- `runaway.dll` next to the other mods.
- `runaway.ball` goes into `badball_foundry/balls/` (the foundry reads
  its own folder; the tag `0x80` is pinned in BOTH files).
- Reboot after adding. Without this DLL the ball still spawns and runs
  pure native (`chase_range=0` sits HOME).

## Notes

- Registration retries every tick until the foundry answers: whichever
  DLL loads first, it just works.
- The foundry log says `brain ACTIVE for RUNAWAY` when the handoff
  lands; this log (`runaway.log`, next to this DLL) says `registered`.

## Build

`build.sh` (MinGW, 17-entry vtable, nocrt — same recipe as coldball).
Ship: `runaway.dll` + `runaway.ball` + this README.
