# BadballFoundry (HB+ v4)

One mod, many badballs. Each ball is a small DLL: a body (name, size,
look) plus optionally a brain (whatever it does). Add S1 ref points
with the ball's name (`NAME`, `NAME1`..`NAME9`) to any level and each
one spawns that ball.

Shipped balls: `runaway` (flees you), `coldball` (chill / freeze /
cool aura). Every ball is its own DLL.

## The body

A brain mod hands the foundry a `foundry_body_t` (see `foundry_api.h`)
via `Foundry_DefineBody`, in `init` plus a retry in `game_update`:

- identity: `name` (S1 prefix) + `radius`. Chase / home / spin are the
  brain's, not the body's — the foundry spawns every ball with chase
  and home wide and spin zero, and brains adjust from there.
- look: `tint_*` diffuse + `emi_*` emission (`emi_on=1` arms it).
  Paint is opt-in per triple: leave one out and the mesh keeps its own
  materials there, so a custom mesh can arrive fully painted.
- `mesh`: shelf names borrow native shapes through the foundry's own
  per-draw gate (HB+ gives mods no per-ball-draw callback, so the
  foundry installs a verify-or-skip detour at the ball render prologue:
  each draw parks the type's mesh for that one ball and restores). Bell
  is the proven borrow, the rest ride the same path. Anything else names
  a file: `Meshes\<value>.MESH` on disk, loaded once per boot through
  the game's own mesh loader (same call that fills the shelf) — drop
  the `.MESH` next to the game's own, reboot, the log says
  `custom obj=0x...` or falls back to the native body.

Two definers, one name: first wins, second is logged and skipped.

## Install

HB+ v4 loader, `Mods/` folder: `badball_foundry.dll` plus the ball
DLLs next to it. Reboot after adding. Log: `foundry.log` next to the
DLL (INIT first, edges only).

## Notes

- Max 12 types per boot. The foundry's own ball list is the authority
  for which balls are ours — no tag byte, no stamp, no bit cap. Brains
  register by type name. `Foundry_Version()` returns 4 (ctx delivery:
  the void* a brain registers with arrives as `c->ctx` each tick;
  v3 brains keep working unchanged).
- No brain registered for a type: the ball runs pure native.

## Build

`build.sh` (MinGW, 17-entry vtable, nocrt — same recipe as coldball).
Ship: `badball_foundry.dll` + this README.
