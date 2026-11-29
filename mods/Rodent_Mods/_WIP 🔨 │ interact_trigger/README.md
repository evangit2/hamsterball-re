# interact_trigger (v03diag — diagnostic build)

E-key interact system for the hub world. **This build is read-only
toward the game** (logs + census only; no material writes, no physics
writes). It gathers the evidence for the final toggle design.

## What it does

1. **Census** — on every race load, calls the game's own
   `Scene_CollectByNameFilter` (`0x4602F0`) for `N:GOAL`,
   `N:TRIGGER`–`N:TRIGGER9`, `N:BUMPER1`–`N:BUMPER8` and logs every
   matched mesh: `mb … mats=0x… nmat=… name=…`. The `mats=` lines
   decide the sharing question (same pointer on two meshes =
   shared material).
2. **E log** — every E press (`VK 0x45`, rising edge) appends
   `E_IDLE`/`E_ARMED` + ball pos to `interact_trigger.txt` and the log.
3. **Touch hooks** — bumper-style per-frame contact hooks
   (`0x40728F`/`0x408B85`, 5B JMP exact) log first-seen meshes
   (`sample …`) if contacts ever dispatch on the level.

## Files

- `interact_trigger.c` — full source (single file, bass.dll proxy)
- `bass.dll` — compiled mod (rename target's bass.dll to bass_real.dll first)
- `interact_trigger.log` — auto-created next to the DLL
- `interact_trigger.txt` — one line per E press

## Level setup (for the test on your box)

Name any S6 mesh `N:TRIGGER1` (or `2`, `3`…). Drive onto it, press E.
After the run, send back `interact_trigger.log` + `.txt`.

## Notes

- Concept (pending log evidence): same-number meshes toggle as one
  group (bumper-style); E toggles white <-> snapshot restore.
- Bumper mechanism (verified from exe): hit sets per-index board float
  (`+0x6428` Warm-Up, `+0x6448` others, `+0x53FC` arena), per-frame
  decay; no shared-material writes anywhere.
- Pause (`board+0x874`), goal (`board+0xCD0`), quit (`App+0x159`) gated.
- Proven patterns only: touch sites (XRow/bumper layer), tick
  `0x46C1F1` 5B (warp v8.5), material walk `MB+0x24/+0x28` stride
  `0x50` (ice_mod), Collect `0x4602F0` (native bumper path).
- Crash-tested via hbtestd `test_dll_mod`: OK, no crash.
