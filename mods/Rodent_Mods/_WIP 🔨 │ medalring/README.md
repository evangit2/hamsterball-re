# Medalring Mod (bass.dll proxy)

S1-driven recolorable spheres. Each `MEDALRING(X,Y)` ref point in a level's
MESHWORLD spawns one solid, collidable sphere whose color comes from
`medalring.txt`.

## Setup

1. Rename your original `bass.dll` to `bass_real.dll`.
2. Copy this mod's `bass.dll` + `medalring.txt` into the game folder.
3. Copy `MetalRing.MESHWORLD` into the game's `Levels/` folder
   (the mod loads it as `Levels\MetalRing`).
4. Add S1 ref points named `MEDALRING(X,Y)` to any level MESHWORLD
   (e.g. `MEDALRING(0,0)`, `MEDALRING(1,2)`). Any number of them.
5. Edit `medalring.txt`, then (re-)enter the level. The file is read
   **once per board load** — no mid-level reload.

## medalring.txt

Variables map an (X,Y) key to a value 0-5 (a missing key = 0):

```
0,0=3
1,0=1
2,0=5
```

Colors define the full material spectrum per value (floats 0-1, alpha 1.0):

```
[Color3]  # gold
Diffuse=1.000,0.843,0.000,1.000
Ambient=1.000,0.843,0.000,1.000
Specular=1.000,1.000,1.000,1.000
Emissive=0.000,0.000,0.000,1.000
Power=30.0
```

Defaults shipped for testing:

| value | color     | Diffuse       |
|-------|-----------|---------------|
| 0     | black     | 0,0,0         |
| 1     | bronze    | 0.804,0.498,0.196 |
| 2     | silver/grey | 0.75,0.75,0.75 |
| 3     | gold/yellow | 1,0.843,0   |
| 4     | white     | 1,1,1         |
| 5     | cyan blue | 0,0.9,1       |

Ambient defaults = Diffuse, Specular = light gray (white for gold/silver),
Emissive = black, Power 10-30. Edit freely — every field above is live.

## How it works

- Board-change polling thread (150ms): `App+0x220 -> +0x0C` board,
  `board+0x8AC -> +0x480` MeshWorld, S1 list at `+0x898/+0xCA0`.
- Each `MEDALRING(X,Y)` spawns one `MetalRing.MESHWORLD` sphere at the
  ref position via `Fallout_ctor 0x43BBC0` + 4 list registrations
  (`board+0x2578`, `board+0xCD4`, physics `board+0x8B0 -> +0x18`,
  scene `board+0x8AC -> +0x480 -> +0x1C`), so it renders AND collides.
- Each spawn loads a fresh mesh and tints its own material array
  (`MeshWorld+0x28`, stride `0x50`: Diffuse `+0x04`, Ambient `+0x14`,
  Specular `+0x24`, Emissive `+0x34`, Power `+0x44`), so rings sharing
  a level keep independent colors. Max 64 rings per board.
- Diagnostics in `medalring.log` next to the DLL.

## Files

- `bass.dll` — the mod (proxy: forwards to `bass_real.dll`)
- `medalring.c` — source
- `medalring.txt` — variables + colors (auto-created with defaults)
- `MetalRing.MESHWORLD` — placeholder white sphere (radius 40), replace
  with your real ring mesh later (keep the filename or edit the
  `"Levels\\MetalRing"` string). Must be single-leaf (`sub_level_count=0`),
  `has_tex=0`, unnamed geom for solid collision.
