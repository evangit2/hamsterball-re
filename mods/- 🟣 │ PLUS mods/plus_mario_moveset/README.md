# Mario Moveset (HB+ v2.1) — v01 proof-of-life

 libsm64 Mario controller inside Hamsterball. One DLL, libsm64 statically linked.

 ## Install
 1. `plus_mario_moveset.dll` -> game `Mods/` folder
 2. Your SM64 US ROM -> `Mods/baserom.us.z64` (8,388,608 bytes; the mod
    refuses anything else — dump your own cart, no Nintendo bytes shipped)
 3. `ModConfig.ini`: `ShowConsole=1` — all diagnostics go to the loader console

 ## Keys (camera fixed)
 - Arrows = run, `Space` = A (jump), `X` = B, `Z` = Z-trigger
 - Options menu: Mario Moveset toggle

 ## Expected console (paste ALL of it back on failure, untrimmed)
 - `[Mario] INIT mod=v01 ...`
 - `[Mario] INIT rom=8388608 floor_check=...`
 - `[Mario] SPAWN id=0 floor_check=0` (want 0)
 - `[Mario] t=60 pos=... act=0x... anim=... vy=... tris=752` every 60 ticks

 ## v01 limits (known, not bugs)
 - Flat test floor at y=0, real level geometry ignored (v02)
 - Ball mesh still a ball; Mario invisible but his position drives it (v03)
 - Tick runs once per ball update (~60Hz vs SM64's 30Hz: he runs fast)

 ## Build
 - MinGW (tested): `./build.sh` -> `plus_mario_moveset.dll`
 - VS (untested): open `plus_mario_moveset.vcxproj` (Dynamic Library, Win32),
   `msvc_compat.h` is force-included (`/FI`) to neutralize GCC attributes.
   Paste any compile errors back verbatim.
