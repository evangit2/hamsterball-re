# hub_keypress v01 — hold-key power-switch recolor (bass.dll proxy)

S1 refs named `KEYPRESS(X)` (X = single keyboard char, e.g. `KEYPRESS(E)`)
mark powerable objects. While that key is physically held, the object's
material switches to the powered set; on release the native material is
restored. N refs per level, each with its own key.

## Config — `keypress.txt` (next to the DLL, in the game folder, hot re-read)

```
DiffuseR: 0.0
DiffuseG: 1.0
DiffuseB: 1.0
DiffuseA: 1.0
AmbientR: 0.0
AmbientG: 0.2
AmbientB: 0.2
SpecularR: 1.0
SpecularG: 1.0
SpecularB: 1.0
SpecularPower: 60.0
EmissiveR: 0.0
EmissiveG: 0.5
EmissiveB: 0.5
```

- One shared powered set for v01 (per-key sets later). Missing file:
  auto-created with the cyan default above.
- Tune live, then hand the final values over to bake in.

## Behavior

- No code patches: polls from a 16ms worker thread (the `0x46C1F1` tick
  hook doesn't fire on this build's race path; `GetAsyncKeyState` is
  thread-safe). Pause/quit gated.
- Target mesh = S6 geom with the nearest centroid to the ref point;
  material row = `MW+0x28 + MB+0x04*0x50`, full native 0x50B row saved
  per board and restored on release. S6 files are octree leaves — the
  walk is recursive depth-first via `level+0x18`.
- Key map: letters `A-Z`, digits `0-9` (case-insensitive); anything else
  logged + skipped. Missing geom in range: logged `MISS`, ref skipped.
- Log (`hub_keypress.log`, game folder): `INIT`, per-board `FOUND`
  (ref/key/geom/dist), edge-only `POWER ON` / `POWER OFF`.

## Build

```
i686-w64-mingw32-gcc -shared -o bass.dll hub_keypress.c -lwinmm \
  -Wl,--enable-stdcall-fixup -Wl,--kill-at -O2 -static -static-libgcc \
  -Wl,--add-stdcall-alias -msse2 -mfpmath=sse
```

## Install

Rename stock `bass.dll` → `bass_real.dll`, drop this `bass.dll` +
`keypress.txt` in the game folder, place `KEYPRESS(X)` refs in the
level, hold the key in-race.
