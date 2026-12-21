# level_randomizer (HB+ v1.8)

Decider side of the global_mod race override (bus-only; no txt handoff). Randomizes level order.

## Does
- Seed and mode are orthogonal (v1.7): `seed=` picks the seed (number =
  deterministic; `random`/omitted = fresh each launch); `mode=shuffle`
  (default) draws a true permutation, `mode=random` draws independently
  per slot (repeats allowed) with ANY seed -- e.g. `seed=424242` +
  `mode=random` is a designated chaos order. `seed=chaos` remains as a
  deprecated alias for `seed=random` + `mode=random`. `seed=61230` =
  special sequence.
- At startup publishes the order table per slot on HamsterBus:
  `race.<slot>.content` (content race id; 0 = custom/secret) +
  `race.<slot>.pathhash` (FNV-1a of the canonical path of perm[slot]).
  Re-published unchanged on board change.
- v1.4: ONE order table per session -- the equivalent of shuffling the
  RaceData entries at game open. Slot S always loads race perm[S] (mesh +
  name/times/music/UI/icons follow the content race). Race 1 included.
  With `seed=random`/`seed=chaos` (or no seed line) the order changes
every launch (tick-mixed).
- global_mod reconstructs the canonical path from its own race tables
  and loads the permuted file only when it hashes to the published
  value (stale/foreign picks ignored). Custom/secret picks (seed 61230
  tail, `kSpecialPaths`) hash to no stock spelling and are DECLINED by
  global_mod (loud `[raceovr] DECLINED` log) — express them via
  RaceFiles.txt. Requires the bus-override global_mod (post-v39.98).

## Publishes / listens
- Publishes: `race.1.content` .. `race.15.content` (content race ids)
  + `race.1.pathhash` .. `race.15.pathhash` (LEVEL notes, float bits =
  FNV-1a of canonical path, e.g. `levels\Tower`).
- Listens to: Profile race/board changes via game_update polling.

## Install
Copy level_randomizer.dll into the loader's Mods folder alongside
global_mod. Optional `randomizer.txt` next to it:
  seed=random     fresh seed each launch [default]
  seed=<n>        deterministic seed (61230 = special sequence)
  mode=shuffle    each race exactly once (default) / mode=random = independent draws
  enabled=0       publish nothing

Log: level_randomizer.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt)
