# BadballFoundry (HB+ v3)

One mod, many badballs. Each `balls/*.ball` file describes a ball's
BODY (spawn numbers, look); add S1 ref points with that name (`NAME`,
`NAME1`..`NAME9`) to any level and each one spawns that ball. What the
ball DOES is brain code in a separate mod (see below) — the file holds
no AI, no knobs for it, just the constructor args and the paint.

Shipped bodies: `8ball` (classic size, always chases natively), `cold`
(icy paint), `fire` (ember paint), `glass` (small, sits HOME).

## The file

- spawn: `name` (S1 prefix), `radius`, `chase_range` / `home_range` /
  `spin` go straight into the loader's `CreateBadBall` (huge range =
  always comes at you, 0 = sits).
- look: `tint_*` diffuse + `emi_*` emission (`emi_on=1` arms it).
- `mesh=`: shelf names borrow native shapes through the foundry's own
  per-draw gate (HB+ gives mods no per-ball-draw callback, so the
  foundry installs a verify-or-skip detour at the ball render prologue:
  each draw parks the type's mesh for that one ball and restores). Bell
  is the proven borrow, the rest ride the same path. Anything else names
  a file: `Meshes\<value>.MESH` on disk, loaded once per boot through
  the game's own mesh loader (same call that fills the shelf) — drop
  the `.MESH` next to the game's own, reboot, the log says
  `custom obj=0x...` or falls back to the native body.

## Install

HB+ v3 loader, `Mods/` folder: `badball_foundry.dll` + `balls/` next to
it. Reboot the game after adding files. Log: `foundry.log` next to the
DLL (INIT first, edges only).

## Notes

- Max 12 types per boot. The foundry's own ball list is the authority
  for which balls are ours — no tag byte, no stamp, no bit cap. Brains
  register by type name.
- Do NOT run standalone `coldball.dll` next to `cold.ball`: both spawn
  from the same S1 refs and every point gets twins.

## Brains are separate mods

Behavior lives in brain mods (see `foundry_api.h`): they call
`Foundry_RegisterBrain(name, tick, ctx)` — in `init` plus a retry in
`game_update`, init order isn't guaranteed — and the foundry calls
`tick` once per live ball per tick. A brain owns everything about the
motion: chase, touch, aura, caps, bus notes (it brings its own bus).
No brain registered for a type: the ball runs pure native.
`runaway` (next door) is the example: it flees the player and
publishes `runaway.near` — and it carries its own body too
(`Foundry_DefineBody`), so it ships as one DLL, no `.ball` file.

## Build

`build.sh` (MinGW, 17-entry vtable, nocrt — same recipe as coldball).
Ship: `badball_foundry.dll` + `balls/` + this README.
