hub_clean_entry v11 — hub-world clean entry (hide READY/SET/GO, live ball, no timer/target).

What it does (ENABLE=1)
- Countdown phases run their NATURAL course: the level banner (race name
  on yellow strip) shows for its full normal time, then play continues.
  Nothing is cut short. done flips 0->1 on its own (rig-verified).
- READY/SET/GO hidden: render gate 0x41B829 JE->JMP takes the native
  countdown-done path for the number section only. That section draws the
  phase textures readytext/settext/gotext.png (App+0x394/398/39C), so
  READY/SET/GO never draws; banner draws before the gate, untouched.
  Render-only, does not touch the state machine.
- Ball drivable during countdown: update-side steering block reads
  done=[edx+0x3A4C] at 0x4085C3 and skips ALL force computation while 0
  (je 0x408634 at 0x4085CB). The mod patches it JE->JMP (verify-or-skip,
  restored on ENABLE=0), zeroes ball+0x808 per tick, and forwards the
  four arrow bytes App-buffer -> ball-buffer (the steer block reads the
  ball's own buffer). BUT the native input->force path stays dead while
  done==0 (rig-proven: keys present, guards pass, zero accumulation).
  So the mod also applies camera-relative arrow force itself during
  done==0 (v11 countdown_drive: yaw = ball+0x198, 30 units/sec * real
  dt; Up verified +X at Warm-Up spawn, matching native post-GO). Y
  untouched. Every other guard stays native: ball+0x768 / +0x2F9 /
  +0x300 / +0x324, ghost +0x18, f808 decrement.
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
- steer 0x4085CB (JE 74 67 -> JMP EB 67, countdown force gate)
- No other patches. Countdown update, sounds, banner, events run stock.
