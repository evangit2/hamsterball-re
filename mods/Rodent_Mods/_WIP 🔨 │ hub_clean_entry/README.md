hub_clean_entry v02 — hub-world clean entry (hide 3-2-1, live ball, no timer/target).

What it does (ENABLE=1)
- Countdown phases run their NATURAL course: the level banner shows for
  its full normal time, then play continues. Nothing is cut short.
- 3-2-1 numbers hidden: render gate 0x41B829 JE->JMP takes the native
  countdown-done path for the number section only (phase->App+0x394/398/39C
  draws skipped; banner draws before the gate, untouched).
- Ball live from spawn: input gate 0x4085CB JE->JMP opens the per-ball
  input processing (board+0x3A4C check) so the ball steers while the
  banner/phases run. Event/goal handlers keep their own countdown gates.
- Timer + Target hidden: HUD-global alpha board+0x4340=0 (digits, Target,
  and blot share the global — blot hides too).
- ENABLE=0: all native (both .text gates restored, alpha restored to 1.0).

Gate (EXTERNAL binary flag)
- hub_clean_entry.txt next to the DLL, re-read ~1/sec so any outside
  tool/mod can flip it live:
  ENABLE=1 -> clean entry active
  ENABLE=0 -> native behavior
- Missing file -> auto-created with ENABLE=1, treated as ON.
- Both .text gates are verify-or-skip (exact bytes, else no write) and
  applied only on state change.

Hook map (verify-or-skip, landing-checked)
- tick 0x46C1F1 (sig 5E 83 C4 08 C3, the only hook)
- numbers 0x41B829 (JE 0F 85 08 02 00 00 -> JMP E9 09 02 00 00 + NOP)
- input 0x4085CB (JE 74 67 -> JMP EB 67)
- No other patches. Countdown update, sounds, and banner run stock.
