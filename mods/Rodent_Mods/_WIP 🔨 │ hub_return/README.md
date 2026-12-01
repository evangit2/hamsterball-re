hub_return — hub-world cornerstone (A: results intercept, B: mini transform,
C: dynamic N:GOAL(name) routing).

What it does
- Win a level: N:GOAL touch snapshots the finishing size (one-shot save,
  size_carry v07 logic: radius + speed = radius/5.2).
- Dismiss the results screen: board+0x14 (0x4130A0) fires and ARMS the
  return (results + high scores still show first).
- DONE (highscores) or PLAY! (NEXT UP): menu-button +0x14 fires while
  armed -> swallowed, hub LOADs next tick via App_StartPracticeRace.
  Hub builds where NEXT UP would have.
- Timeout (no save): nothing arms, native chain untouched.
- Time trial: same N:GOAL save + same 0x4130A0 dismiss, but TT goes
  straight to the race list, so the LOAD schedules at dismiss time
  (App+0x23C==1).
- The four rules: enter a mini at any size -> spawn double; win at any
  size -> hub at half the win size; quit from pause -> hub at 13 (half
  of normal); restart -> natural size. Full-size WARP legs carry the
  win size unchanged.
- Outbound: S1 warp points (time_warp's pattern, same offsets) — WARP(name)
  full-size LOAD, WARPMINI(name) mini leg (double on spawn). 25u proximity,
  one LOAD per board. No event planes.
- Inbound default: S1 RETURN(name[,spawn]) points — the level declares
  its exits. Win -> native LOAD of the race whose point is nearest the
  win spot (natural start; spawn numbers parsed, stored and logged,
  dynamic spots come later). Name space = display/short/tag/levelN/slot
  (Dizzy Race, dizzy, 4, Warm-Up...), case-insensitive.
  Precedence: N:GOAL(name) file > nearest RETURN > static hub.
  Size carries as-is (warp-like).

Dynamic hub: N:GOAL(name) (rig-proven 2026-12-01)
- Author N:GOAL(levelname) anywhere (secret goals welcome, several per
  level). Slot 1 reads root Level1.MESHWORLD; name = Levels\<name> (or
  .MESHWORLD suffixed), path chars rejected, missing file falls back.
- Live memory census: the parser truncates every MB name to bare "N:GOAL"
  (all goals identical live; suffix survives only in the raw file image),
  so the mod recovers the destination by position: at boot it self-parses
  root Level1 (S1 START-set verify against the live board), records every
  N:GOAL* center. At SAVE it snapshots the ball pos; the tick resolver
  latches the nearest center within 100u. The ball rests inside the
  trigger it touched (d^2 ~ 0), so nearest-wins: no spacing rule, just
  don't overlap triggers. A repair cave (0x40CEA9 site 0x40CEA2, NUL
  byte 6, verify-or-skip) covers files whose parser keeps the tail.
- Return: results-dismiss with a latched file swaps that file over root
  Level1, LOADs slot 1 (Warm-Up constructor), restores root at spawn
  (disk ends pristine, md5-verified), then applies the mini transform.
  Bare N:GOAL (no parens) = static hub slot from hub_return.txt.

Config (hub_return.txt, auto-created next to the DLL)
- HUB_SLOT=n (1-15, default 1). Point at your hub's race slot.

Hook map (all verify-or-skip, landing-checked)
- tick 0x46C1F1 / DCE 0x40C5D0 / results 0x4130A0 (arm-only logger) /
  menu 0x449750 (the intercept) / builder 0x40A920 (backstop logger) /
  dispatch 0x46CEB8 (click logger) / goalname 0x40CEA2 (NUL byte 6).
- S1/S4 router slots stay unpatched (hidden je landing at +3 crashes).
- Stolen rel8/rel32 never replayed blindly (jne-FAR / jmp-FAR trampolines).
