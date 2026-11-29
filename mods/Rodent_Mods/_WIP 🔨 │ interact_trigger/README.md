# interact_trigger (v05 — diagnostic build)

E-key interact system for the hub world. **This build is read-only
toward the game** (logs + census only; no material writes, no physics
writes). It proves the input path and gathers level evidence.

## What it does (all proven on rig 2026-11-29)

1. **E log** — EVERY E press (`VK 0x45`, rising edge) with a live ball
   appends `E_IDLE`/`E_ARMED` + ball pos to `interact_trigger.txt`
   and the log, even at spawn with zero movement. Proven:
   `E_IDLE ... ball=(23.4,66.1,-13.4)` from a live Warm-Up race.
2. **Census** — once per board when the ball has MOVED, calls the
   game's own `Scene_CollectByNameFilter` (`0x4602F0`) for `N:GOAL`,
   `N:TRIGGER`–`N:TRIGGER9`, `N:BUMPER1`–`N:BUMPER8` and logs every
   match. Guards: origin reject (menu shells park at 0,0,0),
   moved-gate (menu previews are static), death/pause/goal/quit
   gates. Native Collect HANGS on cyclic menu graphs (frozen game,
   proven) — never call it unguarded.
3. **Touch hooks** — bumper-style per-frame contact hooks
   (`0x40728F`/`0x408B85`, 5B JMP exact, bytes verified). Installed,
   silent until contacts dispatch (never fired on stock Warm-Up —
   plain-track contacts don't reach the event system; registration
   via the Collect path is required, which is why the mod uses it).

## Files

- `interact_trigger.c` — full source (single file, bass.dll proxy)
- `bass.dll` — compiled mod (rename target's bass.dll to bass_real.dll first)
- `interact_trigger.log` — auto-created next to the DLL
- `interact_trigger.txt` — one line per E press

## Level setup

Name any S6 mesh `N:TRIGGER1` (or `2`, `3`…). Touch it, press E.
After the run, the log shows the census + every E press.

## Findings that shape the final toggle

- Bumper mechanism (exe-verified): hit sets a per-index board float
  (`+0x6428` Warm-Up, `+0x6448` others, `+0x53FC` arena) to `1.0`,
  per-frame decay. No material writes anywhere — per-instance by
  construction, shared material untouched. **Do it this way.**
- Native Collect match rule (disasm): mesh name must equal the filter
  (byte-exact); empty filter is NOT a wildcard.
- File-level S6 mats are per-geom (no indices); runtime sharing is a
  loader decision. Runtime mat array found (stride `0x50`,
  D3DMATERIAL8 layout) but writes to it don't render — the renderer
  uses a per-load copy. Live-mat resolution is phase 2 (hook the
  loader or trace `ApplyMat 0x455110` sources).
- Warm-Up census (outside-process walk, 343 nodes): 3× `N:GOAL`,
  14× `E:LIMIT`, 92× `S:Walls(NOSHADOW)`, 58 unnamed — zero
  `N:TRIGGER`, zero bumpers. Numbered-group tests need Beginner+.
- Crash-tested via hbtestd `test_dll_mod`: OK, no crash.
