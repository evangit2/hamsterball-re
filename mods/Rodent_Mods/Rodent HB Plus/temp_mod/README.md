# temp_mod v02

Temperature slowdown/speedup + colors, driven by bus notes.

## In (LEVEL notes, read every tick)

- `temp.gain` — nonzero = actively heating (magnitude scales the rate)
- `temp.cool` — nonzero = actively cooling
- `temp.heat`, `temp.chill` — the same state as sticky floats, WRITABLE.
  An external write is adopted into `temp.value` instantly
  (`value = clamp(heat - chill)`; use them exclusively, not both at once).
  Writing `temp.chill = 1` is an instant max-chill.
- `temp.freeze` — seconds remaining, WRITABLE. Ticks down 1/60 per
  unpaused tick. While positive the ball is hard-locked (see below).

## Out

- `temp.value` — current temperature in [-1,+1] (+hot, -cold, 0 neutral).
  Drifts back to 0 when neither gain nor cool is active. Saved by
  save_keeper like any other note.
- `temp.heat`, `temp.chill`, `temp.freeze` — published back every tick
  (heat/chill mirror the value; freeze mirrors the countdown).
- `temp.frozen` — PULSE rung once each time a freeze starts.

## Effects (every index-0 ball: P1 + twin)

- Pace: `speed_mult` = 1 + 0.5*heat − 0.4*cold (min 0.2). Full heat is
  +50% speed (the lava number); full cold is −40%.
- Color: tint multiplier — hot red (1,1−h,1−h), cold blue (1−c,1−c,1),
  neutral (1,1,1).
- Freeze: while `temp.freeze` > 0 the ball is hard-locked — mult forced
  to 0, position clamped to the spot captured at freeze start, velocity
  (ball+0x17C) and acceleration (ball+0x170) zeroed every tick, tint
  held full-cold blue. Chill stays pinned (no tick-down) until the thaw.

Full swing takes ~4 seconds at gain/cool of 1. Frozen while paused,
reset to 0 on level start.

## Log

`temp_mod.log`: INIT line, level-start resets, and one line with the raw
tint bits before the first write (proves the neutral value).
