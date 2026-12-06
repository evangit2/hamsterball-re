# temp_mod

Temperature slowdown/speedup + colors, driven by bus notes.

## In (LEVEL notes, read every tick)

- `temp.gain` — nonzero = actively heating (magnitude scales the rate)
- `temp.cool` — nonzero = actively cooling

## Out

- `temp.value` — current temperature in [-1,+1] (+hot, -cold, 0 neutral).
  Drifts back to 0 when neither gain nor cool is active. Saved by
  save_keeper like any other note.

## Effects (every index-0 ball: P1 + twin)

- Pace: `speed_mult` = 1 + 0.5*heat − 0.4*cold (min 0.2). Full heat is
  +50% speed (the lava number); full cold is −40%.
- Color: tint multiplier — hot red (1,1−h,1−h), cold blue (1−c,1−c,1),
  neutral (1,1,1).

Full swing takes ~4 seconds at gain/cool of 1. Frozen while paused,
reset to 0 on level start.

## Log

`temp_mod.log`: INIT line, level-start resets, and one line with the raw
tint bits before the first write (proves the neutral value).
