hub_clean_entry v12 — hub-world clean level entry: instant-GO live board, no READY/SET/GO, no timer/target.

What it does (ENABLE=1)
- Instant GO: when the engine's own ready signal fires (board+0x3620 > 25,
  spawn long done), the mod sets board+0x3A4C done 0->1. The whole race
  then runs natively live under the banner: input producer, entities,
  RNG, music, timers, physics. Re-asserted every tick (idempotent).
- Countdown phases are superseded (phase machine freezes at READY, never
  advances). READY/SET/GO sounds never fire. No other phase readers exist.
- Banner: the yellow race-name strip is drawn by native code whose only
  lifetime input is board+0x29B8 (800->-800, done-independent) plus the
  non-party/practice profile flags. The mod never touches it.
- Numbers/RSG hidden: render gate at 0x41B829 (JE->JMP) plus the native
  done==1 skip. No state machine touched.
- Timer/target hidden: HUD-global alpha board+0x4340 = 0 per tick.
- Ball drivable from frame one: native producer (steer block at 0x4085C3
  passes natively once done==1). Steer JE->JMP + ball+0x808 zeroing +
  App->ball arrow-byte forwarding retained for the pre-flip window.
  v11 mod-side drive retained dormant in source as fallback.
- Impact_freeze: zeroes ball+0x808 per tick while done==0 (pre-flip).
- READY/SET/GO hidden: render gate 0x41B829 JE->JMP takes the native
  countdown-done path for the number section only. That section draws the
  phase textures readytext/settext/gotext.png (App+0x394/398/39C), so
  READY/SET/GO never draws; banner draws before the gate, untouched.
  Render-only, does not touch the state machine.
- Ball drivable from frame one: instant GO flips done before the player
  can touch input, so update-side steering (0x4085C3 block) and the whole
  native input producer run from the start. Steer JE->JMP + ball+0x808
  zeroing + App->ball arrow-byte forwarding retained for the pre-flip
  window only. (v11 mod-side drive superseded, dormant in source.)
  Every other guard stays native: ball+0x768 / +0x2F9 / +0x300 / +0x324,
  ghost +0x18, f808 decrement.
- impact_freeze: zeroes ball+0x808 per tick while done==0 (the
  time_warp/level_warp flag; native writers: spawn/E:ACTION=10,
  N:WATER, entity-init=50, E:CATAPULTBOTTOM=1000, per-tick decrement).
- No synthetic input (v09): real keys drive the ball natively through
  the open steer gate. Removed the v07/v08 rig aid that wrote 0x80 to
  the key buffers every 15 ticks (ball auto-rolled with no key held).
  DIAG still logs the real key byte (up=..).
- Timer + Target hidden: HUD-global alpha board+0x4340=0 (digits, Target,
  and blot share the global — blot hides too).
- ENABLE=0: all native (both .text gates restored, alpha restored to 1.0).

DIAG (countdown only, every 15 ticks)
- DIAG done=0 ph=.. f808=.. up=.. ax=.. az=.. x=.. z=..
  g768=.. g2f9=.. g300=.. g324=.. (steer-block sub-gates for the ball)

Gate (EXTERNAL binary flag)
- hub_clean_entry.txt next to the DLL, re-read ~1/sec so any outside
  tool/mod can flip it live:
  ENABLE=1 -> clean entry active
  ENABLE=0 -> native behavior
- Missing file -> auto-created with ENABLE=1, treated as ON.
- Both .text gates are verify-or-skip (exact bytes, else no write).

Hook map (verify-or-skip, landing-checked)
- tick 0x46C1F1 (sig 5E 83 C4 08 C3, the only hook)
- numbers 0x41B829 (JE 0F 85 08 02 00 00 -> JMP E9 09 02 00 00 + NOP)
- steer 0x4085CB (JE 74 67 -> JMP EB 67, pre-flip force gate)
- instant GO: board+0x3A4C done 0->1 written per tick once board+0x3620 > 25
  (idempotent byte write). No other patches. Countdown update runs stock
  (phases freeze at READY by design); banner, timer, music, events, physics
  all run their native post-GO paths.
