# Mario Moveset (HB+ v2.1) — v01b

 libsm64 Mario controller inside Hamsterball. Single DLL, libsm64 statically linked.

 ## Build (MSVC — this is the supported path)
 1. Unzip, open `plus_mario_moveset.vcxproj` in VS2022
 2. Build Release | Win32 → `Release/plus_mario_moveset.dll`
 3. If errors: paste the Output-pane Build text back verbatim

 MinGW `./build.sh` also compiles, but MinGW DLLs crash this loader at boot
 (proven with an empty probe) — install only your MSVC-built DLL.

 ## Install
 1. Your-built `plus_mario_moveset.dll` -> game `Mods/` folder
 2. SM64 US ROM -> `Mods/baserom.us.z64` (exactly this name, 8,388,608 bytes)
 3. `ModConfig.ini`: `ShowConsole=1` — all diagnostics go to the loader console

 ## Keys (camera fixed)
 - Arrows = run, LeftShift = A (jump), LeftCtrl = B, X = Z-trigger (all remappable)
 - Options menu: Mario Moveset toggle

 ## Expected console (paste ALL of it back on failure, untrimmed)
 - `[Mario] INIT mod=v01b ...`
 - `[Mario] FIRST_TICK: loading ROM now`
 - `[Mario] GLOBAL_INIT_OK` + `[Mario] INIT rom=8388608 ...`
 - `[Mario] SURF_OK floor=0` + `[Mario] SPAWN id=0 ...`
 - `[Mario] t=60 pos=... act=0x...` every 60 ticks

 ## v01 limits (known, not bugs)
 - Flat test floor at y=0, real level geometry ignored (v02)
 - Ball mesh still a ball; Mario invisible but his position drives it (v03)
 - Tick runs once per ball update (~60Hz vs SM64's 30Hz: he runs fast)
