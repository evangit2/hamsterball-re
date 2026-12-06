# goal_guard (HB+)

HB+ port of the _WIP 8ball_goal_fix bass proxy. The original stays as is.

## Does
- Installs the same three crash guards (goal-finished flags, show-results
  flag, score-action float write): a non-player ball (index < 0) touching
  N:GOAL or the score action first no longer crashes the finish. .text
  installs are lazy one-shot from game_update, verify-or-skip, logged.
- Records the touching ball (size + chrome flag) in the guard caves and
  publishes once per race — but only if it was truly first (skipped when
  results are already showing).

## Ports
- Listens to: sys.race_reset (resets the once-per-race latch).
- Publishes: goal.npc_size (LEVEL note: recorded radius),
  goal.npc_chrome (LEVEL note: 1 = chrome (AI flag clear), 0 = standard),
  goal.npc_type (LEVEL note: shared type index 0-6, stamp wins),
  goal.npc_first (PULSE bell, rung after the notes).

## Install
Copy goal_guard.dll into the loader's Mods folder.
Log: goal_guard.log (game dir).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
