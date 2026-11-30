hub_return v01 — hub-world cornerstone (A: results intercept, B: mini transform).

What it does
- Win a level: N:GOAL touch snapshots the finishing size (one-shot save,
  size_carry v07 logic: radius + speed = radius/5.2).
- Dismiss the results screen: the dismiss click runs board+0x14 = 0x4130A0.
  Hook swallows it when a win is pending and LOADs HUB_SLOT next tick via
  App_StartPracticeRace (0x428C50, level_warp's call). Game fade-out runs;
  the hub builds where the menu would have, at the same time.
- Timeout (no save): call-through, native results > high scores > NEXT UP.
- Mini machine: leaving the hub (E:WARP fired) doubles the carried size on
  spawn; returning halves it. Small-in starts normal, normal-in shows up
  double (52 radius, speed 10). Round trip closes.
- Outbound: E:WARP(LevelName) touch fires a direct LOAD (same name table
  as level_warp). No fade phases in v01.

Config (hub_return.txt, auto-created next to the DLL)
- HUB_SLOT=n (1-15, default 1). Edit to point at your hub race slot.

Proven live (rig 2026-11-30)
- All 3 hooks install, no boot crash, no timeout-path crash.
- Timeout dismiss runs the FULL native chain (results > high scores >
  NEXT UP), no spurious RETURN.
- jne-FAR trampoline fix: the stolen jne is rel8 and dies if replayed
  blindly — fixed after one 0001:00078EDD crash, verified clean.

Needs your box
- Real goal > SAVE > RETURN > hub LOAD > mini transform. Watch the log
  for SAVE / RETURN / LOAD / MINI lines.
  - If RETURN never fires: send hub_return.log.
  - If it LOADs the wrong slot: set HUB_SLOT in hub_return.txt.

v01 limits: outbound warp cuts directly (no fade/flash polish); swallow
assumes the S1-shaped caller (12 pushed bytes, matches title path).
