# interact_trigger (v02 toggle)

E-key interact system probe for the hub world.

## What it does

1. Touch a platform whose S6 MeshBuffer name starts with `N:TRIGGER`
   (prefix match, so `N:TRIGGER1`, `N:TRIGGER2`… all work) — arms the trigger
   for 1.5s.
2. Press **E** (`VK 0x45`, rising edge) while armed — toggles:
   - off → white: snapshot original materials, set diffuse + ambient RGB = 1,
     append `ACTIVATE …` to `interact_trigger.txt`
   - on → restored: write back the snapshot byte-for-byte,
     append `DEACTIVATE …`
   - 2s cooldown before it can fire again

## Files

- `interact_trigger.c` — full source (single file, bass.dll proxy)
- `bass.dll` — compiled mod (rename target's bass.dll to bass_real.dll first)
- `interact_trigger.log` — auto-created next to the DLL (hook + E-press lines)
- `interact_trigger.txt` — one `ACTIVATE …` line per trigger fire

## Level setup

Name any S6 mesh `N:TRIGGER` (or `N:TRIGGER<n>`). No S1 refs needed.
Drive onto it, then press E while touching it.

## Notes

- Toggle with per-platform snapshots (up to 16 platforms, own heap).
  Snapshots drop on board change (warp/load = new MeshBuffers).
- Pause (`board+0x874`), goal (`board+0xCD0`), quit (`App+0x159`) gated.
- Proven patterns only: DCE `0x40C5D0` 8B stub (ice/portal), tick `0x46C1F1`
  5B (warp v8.5), material walk `MB+0x24/+0x28` stride `0x50` (ice_mod).
- Crash-tested via hbtestd `test_dll_mod`: OK, no crash.
