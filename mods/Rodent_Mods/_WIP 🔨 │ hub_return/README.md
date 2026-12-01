hub_return v01 — hub-world cornerstone (A: results intercept, B: mini transform).

What it does
- Win a level: N:GOAL touch snapshots the finishing size (one-shot save,
  size_carry v07 logic: radius + speed = radius/5.2).
- Dismiss the results screen: board+0x14 (0x4130A0) fires and ARMS the
  return (results + high scores still show first).
- DONE (highscores) or PLAY! (NEXT UP): menu-button +0x14 (0x449750) fires
  while armed -> swallowed, hub LOADs next tick via App_StartPracticeRace
  (0x428C50, level_warp's call). Hub builds where NEXT UP would have.
- Timeout (no save): nothing arms, native chain untouched.
- Time trial: same N:GOAL save + same 0x4130A0 dismiss, but TT goes
  straight to the race list, so the LOAD schedules at dismiss time
  (App+0x23C==1). Proven live: TT Intermediate win -> GOAL REACHED
  (Bronze 37.8) -> dismiss -> RETURN TT -> LOAD race=1 -> halve ->
  RESTORE 13.00 + speed 2.5, new board, Warm-Up gameplay in TT mode.
- The four rules: enter a mini at any size -> spawn double; win at any
  size -> hub at half the win size; quit from pause -> hub at 13 (half
  of normal); restart -> natural size. Full-size WARP legs carry the
  win size unchanged. Proven live: TT Warm-Up quit -> QUIT + LOAD race=1
  -> RESTORE 13.00, new board Warm-Up gameplay.
- Outbound: S1 warp points (time_warp's pattern, same offsets) — WARP(name)
  full-size LOAD, WARPMINI(name) mini leg (double on spawn). 25u proximity,
  one LOAD per board. No event planes.

Proven live on rig (tournament Warm-Up, 2026-11-30)
- Timeout dismiss runs the FULL native chain, no crash, no spurious LOAD.
- Simulated win (save 26.0): dismiss arms, PLAY! swallows,
  LOAD race=1, spawn halves 26->13, RESTORE 13.0 + speed 2.5. New board,
  new ball, radius 13.0 read live from memory, gameplay renders.
- Real N:GOAL-touch SAVE + E:WARP outbound still need your box (same DCE
  pattern as proven size_carry v07, but unwatched so far).

Config (hub_return.txt, auto-created next to the DLL)
- HUB_SLOT=n (1-15, default 1). Point at your hub's race slot.

Hook map (all verify-or-skip, landing-checked)
- tick 0x46C1F1 / DCE 0x40C5D0 / results 0x4130A0 (arm-only logger) /
  menu 0x449750 (the intercept) / builder 0x40A920 (backstop logger) /
  dispatch 0x46CEB8 (click logger).
- S1/S4 router slots stay unpatched (hidden je landing at +3 crashes).
- Stolen rel8/rel32 never replayed blindly (jne-FAR / jmp-FAR trampolines).

v01 limits: outbound warp cuts directly (no fade/flash); quit/rollback
with a pending win also return to hub (accepted); PLAY! after a win goes
home instead of racing (by design — the run is over).
