# hub_keypress v05 — hold-key power recolor (bass.dll proxy, summon model)

S1 refs named `KEYPRESS(X)` (X = single keyboard char, e.g. `KEYPRESS(E)`)
summon the keypress object at the ref spot — same pattern as native
BRIDGE summoning its bridge. While that key is physically held, the
summoned object's material switches to the powered set; on release the
native material is restored. N refs per level, each with its own key.

## Install

1. Stock `bass.dll` → `bass_real.dll`, drop this `bass.dll` +
   `keypress.txt` in the game folder.
2. Copy `keypress.MESHWORLD` into the game's `Levels/` folder
   (the mod loads `Levels\keypress` at each ref).
3. Place `KEYPRESS(X)` refs in the level, hold the key in-race.

## Config — `keypress.txt` (next to the DLL, hot re-read)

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

- One shared powered set for v05 (per-key sets later). Missing file:
  auto-created with the cyan default above.
- Tune live, then hand the final values over to bake in.

## Behavior

- Summon (no engine patches): `operator_new(0x10D0)` →
  `MeshWorldCtor 0x461510` (`Levels\keypress`) → `Fallout_ctor 0x43BBC0`
  at ref xyz → 4× `AthenaList_Append 0x453810`
  (`board+0x2578`, `board+0xCD4`, `mainCol+0x18`, `mdb+0x1C`) —
  the medalring sequence verbatim.
- S1 scan retries until the level is ready (a one-shot scan races level
  init and silently misses); registrations are healed if the lists get
  finalized after the append.
- Key map: letters `A-Z`, digits `0-9` (case-insensitive); anything else
  logged + skipped. Missing mesh file: logged `MISS`, ref skipped.
- Polls from a 16ms worker thread (`GetAsyncKeyState` is thread-safe);
  recolor pause/quit gated, spawn path ungated.
- Log (`hub_keypress.log`, game folder): `INIT`, per-board `FOUND`
  (ref/key/pos), `SUMMONED` (obj/meshRows), edge-only `POWER ON` /
  `POWER OFF`.

## Build

```
i686-w64-mingw32-gcc -shared -o bass.dll hub_keypress.c -lwinmm \
  -Wl,--enable-stdcall-fixup -Wl,--kill-at -O2 -static -static-libgcc \
  -Wl,--add-stdcall-alias -msse2 -mfpmath=sse
```

`--kill-at`: plain `BASS_*` exports only.
