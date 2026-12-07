# global_mod (HB+ — full touch rewire, trial by fire)

HB+ port of the bass-proxy The Global Mod
(`mods/Rodent_Mods/_WIP The Global Mod`). The original stays as is.
Chapter copies live in `src/`; originals untouched. Port-only diffs are
marked `GM_HBPLUS` / `HB+`.

## Policy (2026-12-07)
- `g_gmFeaturesOn = 1`: all feature flags set, update/create/render
  behaviors awake.
- Slot 29 (collision dispatcher) STAYS native (decision 2026-12-06).
  Every touch reaction the inlined dispatcher used to own is rewired to
  the loader's `event_collide` reports instead, in `global_mod_shell.c`.
  Names the native dispatcher owns itself (DCE-16: E:JUMP, E:LIMIT,
  E:ACTION, E:BREAK, E:TRAJECTORY, E:NODIZZY, E:SAFESWITCH, N:BRIDGE,
  N:SWIRL, N:TARPIT, N:WATER, N:WATERWHEEL, N:WHEELEMBED, N:SECRET,
  N:UNLOCKSECRET, N:NOCONTROL) are deliberately absent — native runs
  those, the port stays out of the way.
- E:LIMIT (Odd flavor) is native-only: the gravity-gated global
  suppression can't be done from a report (can't veto native), so the
  wrong-gravity kill may still fire on gravity levels. Known gap.
- No float logging anywhere (wsprintfA rule); math via x87 (no libm).
- Logs: `global_mod.log` (INIT + `[cat]`/`[tower]`/`[odd]`/`[toob]`/...
  per-touch lines), `globalmod_created.txt` (census + creates).

## Rewired (report-driven)
Tower: CATAPULTBOTTOM, OPENSESAME, TRAPDOOR, BITE, MACETRIGGER, MACE.
Bumpers, HELP/UNHELPINERTIA, VACPOPOUT, ZOOP. Neon LIGHTSOFF/ON.
CALLHAMMER, HAMMERCHASE, BONKPOPUP. Saws ALERT1-4/ACTIVATE1-2, judges,
SCORE, bell. Gravity, jump pipes, SHRINK/GROW, DROPLIFT, pipes
(RANDOM/GROW/CHROME/BRANCH), LIMITX/Z/PIPE1/2, SWALLOW, BRANCH(A)/(B),
ALERTSAW4, SAWTEETH, LAUNCH, GLASS, TENBONUS1/2, PEGS/TRAPPOP/NOPEGS,
HEATON/OFF, BOUNCE.

## Still dark (needs per-fn RE before a safe proxy exists)
Mesh-object handlers with no safe stand-in: N:SPEEDCYLINDER (sound),
N:NEONPLATFORM, N:SPINNY, N:SPINNER, N:SQUAREWOBBLY, N:WAVY,
N:ONROTATOR, N:ONGEAR, N:EXTRATIME. Passing the wrong object to the
rider/activate fns risks heap corruption, so these wait for Ghidra
time. None gates early progression.

## Ports
- Listens to: `sys.race_reset` (drops per-race latches), every E:/N: name
  above via the loader's touch reports.
- Publishes: nothing yet.
- Persistence is free: save_keeper persists non-`sys.*` notes.

## Install
Copy global_mod.dll into the loader's Mods folder.
Log: global_mod.log (game dir).

## Build
./build.sh (chapters as C in one TU + C shell + nocrt; MinGW 17-entry
vtable, canonical v3 header). See gm_hbplus.h for the compat policy.
