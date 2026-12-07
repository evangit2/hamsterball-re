# Medal Ring (HB+ port of medalring)

HB+ port of the bass-proxy medalring mod (`mods/Rodent_Mods/_WIP medalring`).
The original stays as is.

## Does

- Scans each board's S1 list for ref points named `MEDALRING(X,Y)` and
  spawns one solid, collidable sphere per ref from `MetalRing.MESHWORLD`
  (`Fallout_ctor 0x43BBC0` + 4 list registrations: `board+0x2578`,
  `board+0xCD4`, physics `board+0x8B0 -> +0x18`, scene
  `board+0x8AC -> +0x480 -> +0x1C`), so rings render AND collide.
- `(X,Y)` looks up `medalring.txt` variables (`X,Y=value 0-5`, missing = 0);
  the value picks one of 6 `[Color0]..[Color5]` full-material slots
  (Diffuse/Ambient/Specular/Emissive RGBA + Power), tinted per-instance
  over the mesh material array (stride `0x50`). Max 64 rings per board.
- Config is read once per board load; edit + re-enter the level to apply.
  Old-board spawns are destroyed (guarded vtable dtor) on board change.
- Pure `onGameUpdate` polling — no threads, no `.text` patches, no DllMain
  work. Quit-flag (`App+0x159`) gated. Log: `medalring.log` next to the
  DLL in the loader's Mods folder (`INIT` line first).

## Ports

- Listens to: nothing (no bus notes, no loader reports).
- Publishes: nothing (no bus notes).
- No persistence needed: rings are rebuilt from the level + `medalring.txt`
  on every board load, so there is nothing for save_keeper to keep.

## Install

Copy `medal_ring.dll` into the loader's Mods folder, `medalring.txt` next to
the DLL in the Mods folder (auto-created with defaults on first run if
missing), and
`MetalRing.MESHWORLD` into the game's `Levels/` folder. Add S1 ref points
named `MEDALRING(X,Y)` to any level MESHWORLD.

## Build

./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
