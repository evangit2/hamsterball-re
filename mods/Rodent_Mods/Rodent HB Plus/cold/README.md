# Cold (HB+ v3) — a foundry brain: the coldball, rehoused.

This is the standalone `coldball` mod ported 1:1 into a foundry brain,
single file. Same S1 name (`COLDBALL`, `COLDBALL1..`), same body (size
26, chase/home huge, ice tint `0.70/0.85/1.00` + cold-blue emission
`0.60/0.85/1.00`), same behavior — but the foundry owns spawning and
looks while this DLL hands over the body definition plus the tick
function (`Foundry_DefineBody` + `Foundry_RegisterBrain` under the name
`COLDBALL`).

Behavior per tick per ball: touch writes bus `temp.chill=1` +
`temp.freeze=2.0` and parks CHASE at 0 so it retreats HOME (restored on
thaw, 60-tick no-retouch so the freeze can't softlock); aura writes
`temp.cool = 1-dist/200` within 200u (single 0 on exit); speed capped
at 45. Requires `temp_mod` for the freeze/chill to do anything, same as
before — harmless without it.

## Install

HB+ v3 loader, `Mods/` folder: one file, `cold.dll`, next to
`badball_foundry.dll`. Remove the old standalone `coldball` — both
would spawn their own COLDBALL otherwise. Reboot after adding.

## Notes

- Log: `cold.log` next to this DLL (`INIT`, `TOUCH`, `THAW` lines).
- Board changes are detected by the foundry tick restarting at 0; owed
  `temp.cool` notes are zeroed on the way out.
- The old per-boot native-speed calibration log is gone — the 45 cap it
  measured is baked in.
