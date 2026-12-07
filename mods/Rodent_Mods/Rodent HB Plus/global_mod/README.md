# global_mod (HB+ frame v1 — port of The Global Mod)

HB+ port of the bass-proxy The Global Mod
(`mods/Rodent_Mods/_WIP The Global Mod`). The original stays as is.
Chapter copies live in `src/`; originals untouched. Port-only diffs are
marked `GM_HBPLUS` / `HB+`.

## Frame v2 policy (trial by fire, 2026-12-07)
- `g_gmFeaturesOn = 1`: all feature flags set, every family awake.
- Slot 29 (collision dispatcher) STILL native (decision 2026-12-06).
  Custom E: responses that lived in the inlined dispatcher stay dark
  until rewired to loader events per family; vanilla-handled planes
  keep working natively.
- Known untested: everything. Send crash addresses + both logs.

## Frame v1 policy (superseded)
- All hooks install lazily from `game_update` (never `DllMain`/threads;
  the `Sleep` is compiled out — the loader wakes mods before any board).
- The level census runs and the per-board ext heap works, but feature
  flags stay clear (`g_gmFeaturesOn = 0` gates `OrBoardFeat`), so every
  handler calls through to native. Vanilla-identical play = the frame wins.
- Slot 29 (collision dispatcher) stays NATIVE on purpose. The HB+ loader
  owns collision reports (decision 2026-12-06); feature reactions get
  rewired to loader events per-family later instead of swallowing the
  dispatcher.
- No float logging anywhere (wsprintfA rule); math via x87 (no libm).

## Ports
- Listens to: nothing yet (frame only).
- Publishes: nothing yet (frame only).

## Next slices (family order TBD by RodentRacer)
Flip `g_gmFeaturesOn` per family once its collision reactions are
rewired to loader events. Suggested first: bumpers (smallest block).

## Install
Copy global_mod.dll into the loader's Mods folder.
Log: global_mod.log (game dir, INIT line first).

## Build
./build.sh (chapters as C in one TU + C shell + nocrt; MinGW 17-entry
vtable, canonical v3 header). See gm_hbplus.h for the compat policy.
