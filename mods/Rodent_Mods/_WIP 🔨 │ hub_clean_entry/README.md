hub_clean_entry — hub-world clean entry (skip 3-2-1 + hide timer/target).

What it does
- ENABLE=1: every in-race tick forces countdown done (board+0x3A4C=1,
  phase=3, timer=0, skip board+0x8B4=1) so Scene_HandleRaceEnd (0x41B130)
  shows no 3-2-1, and forces HUD-global alpha board+0x4340=0 so the
  timer digits + Target (+ blot, same global) are invisible.
- ENABLE=0: native behavior; HUD alpha restored to 1.0 once if needed.
- Paused / goal-reached / quitting ticks are untouched.

Gate (EXTERNAL binary flag)
- hub_clean_entry.txt next to the DLL, re-read ~1/sec so any outside
  tool/mod can flip it live:
  ENABLE=1 -> clean entry active
  ENABLE=0 -> native behavior
- Missing file -> auto-created with ENABLE=1, treated as ON.

Hook map (verify-or-skip, landing-checked)
- tick 0x46C1F1 (sig 5E 83 C4 08 C3). No other patches.

Side effect note: board+0x4340 is HUD-global, so the timer blot hides
with the digits/Target. Intentional for a clean hub entry.
