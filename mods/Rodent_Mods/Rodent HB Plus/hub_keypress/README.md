# hub_keypress (HB+ port of v05)

S1 refs named `KEYPRESS(N)` (N = button slot 1-6) summon the keypress
object at the ref spot. While that button is held (bus slots `key.1`-
`key.6`, rebinds apply), the summoned object's material switches to
the powered set; on release the native material is restored. N refs
per level, each with its own button.

Direct port of `mods/Rodent_Mods/hub_keypress/` v05 (bass.dll proxy):
same summon sequence, same retry-until-ready scan, same heal, same
recolor, same edge logs — minus the proxy, thread, and CRT.

## Does

- Scans S1 for `KEYPRESS(X)` refs every level (retried until level+S1
  ready; no one-shot miss). Letters `A-Z`, digits `0-9`
  (case-insensitive); anything else logged + skipped.
- Summons per ref: `operator_new(0x10D0)` →
  `MeshWorldCtor 0x461510` (`Levels\keypress`) → `Fallout_ctor 0x43BBC0`
  at ref xyz → 4× `AthenaList_Append 0x453810`
  (`board+0x2578`, `board+0xCD4`, `mainCol+0x18`, `mdb+0x1C`) —
  the medalring sequence verbatim.
- Heal pass: verifies the 4 registrations per tick, re-appends missing
  ones until all present (`REAPPEND` / `HEALED` lines).
- Hold-key recolor: powered `keypress.txt` set written to the saved
  mesh+col rows while held, natives restored on release, edge
  `POWER ON` / `POWER OFF` lines. Pause/quit gated.
- Log: `hub_keypress.log` (game dir). `INIT` line first, then
  `log=hub_keypress.log`, per-board `FOUND`, `SUMMONED`, edges.

## Install

Per-level loader mod (see `local_mods.txt` convention):

1. Copy `hub_keypress.dll` into the game's `Localmods/` folder
   (NOT `Mods/` — it must only load on levels with refs).
2. In `local_mods.txt`, add it to the `LEVELS N =` slots whose
   level contains `KEYPRESS(X)` refs:
   `N = (hub_keypress.dll)`. Race slots: 1 Warm-Up, 2 Beginner, 3
   Intermediate, 4 Dizzy, 5 Tower, 6 Up, 7 Neon, 8 Expert, 9 Odd,
   10 Toob, 11 Wobbly, 12 Glass, 13 Sky, 14 Master, 15 Impossible.
3. Copy `keypress.txt` next to the game exe (hot re-read ~1s; missing
   file auto-created with the cyan default).
4. Copy `keypress.MESHWORLD` into the game's `Levels/` folder — the
   shared asset at `mods/Rodent_Mods/hub_keypress/keypress.MESHWORLD`
   (fixed outward-winding version; not duplicated here).
5. Place `KEYPRESS(X)` refs in the level, hold the key in-race.

## Config — `keypress.txt` (same schema as v05)

```
DiffuseR: 0.0
DiffuseG: 1.0
DiffuseB: 1.0
DiffuseA: 1.0
AmbientR: 0.0
AmbientG: 0.4
AmbientB: 0.4
SpecularR: 1.0
SpecularG: 1.0
SpecularB: 1.0
SpecularPower: 60.0
EmissiveR: 0.0
EmissiveG: 0.5
EmissiveB: 0.5
```

One shared powered set (as v05). Tune live; the mod re-reads ~1s.

## Build

./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
Requires HamsterballAPI.h + hbplus_api.h + nocrt.* next to the source.
No per-mod .ini overrides; no Hambus dependency.
