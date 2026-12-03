hub_clean_entry v13 — hub-world clean level entry: instant-GO live board, no READY/SET/GO, no timer/target, full banner life.

What it does (ENABLE=1)
- Spawn-gated instant GO: the mod watches ball0's position each tick and
  flips board+0x3A4C done 0->1 on the spawn TELEPORT (single-tick
  discontinuity >20u). If the ball is born AT spawn (first sighting is a
  sane non-origin pos — the common case, no observable jump), it flips
  immediately. A 30s wall-clock fallback covers boards where no jump is
  ever seen.
  On the same tick it resets the banner counter board+0x29B8=800.
  The whole race then runs natively live: input producer, entities,
  RNG, music, timers, physics. Logged once per board with flip cause.
- v12 flaw fixed: flipping on board+0x3620>25 fired DURING LOAD (that
  signal goes live pre-spawn), and 29B8 ticks 800->-800 from board init
  regardless of done (ticker 0x419E53-0x419E71; done==0 floors at 0,
  done==1 floors at -800) — so v12 burned the full 160-tick banner life
  before the first race frame (rig: no strip ever visible). v13's
  teleport flip + 29B8 reset gives the full native 160-tick sweep from
  spawn: 80 ticks strong + 80 ticks fading/sliding out, identical to
  vanilla's post-GO half plus its pre-GO half.
- Countdown phases are superseded (phase machine freezes at READY, never
  advances). READY/SET/GO sounds never fire. No other phase readers exist.
- Banner: the yellow race-name strip is drawn by native code whose only
  lifetime input is board+0x29B8 (800->-800, done-independent) plus the
  non-party/practice profile flags. The mod writes 800 once at the flip,
  then never touches it — the fade/slide is 100% native timing.
- Numbers/RSG hidden: render gate at 0x41B829 (JE->JMP) plus the native
  done==1 skip. No state machine touched.
- Timer/target hidden: HUD-global alpha board+0x4340 = 0 per tick.
- Ball drivable from frame one: flip lands on the spawn tick, so update-
  side steering (0x4085C3 block) and the whole native input producer run
  from the first live frame. Steer JE->JMP + ball+0x808 zeroing +
  App->ball arrow-byte forwarding retained for the pre-flip window.
  v11 mod-side drive retained dormant in source as fallback.
- Impact_freeze: zeroes ball+0x808 per tick while done==0 (pre-flip).
- No synthetic input (v09): real keys drive the ball natively through
  the open steer gate. DIAG still logs the real key byte (up=..).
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
- instant GO: spawn-teleport (or 30s fallback) flips board+0x3A4C done
  0->1 and resets board+0x29B8=800 once per board. No other patches.
  Countdown update runs stock (phases freeze at READY by design); banner,
  timer, music, events, physics all run their native post-GO paths.
