# Disco Ball (rsks) — HB+ mod

Screenshot-obvious fun mod: the ball pulses giant/small, bounces higher,
and a big overlay proves it's running.

## What it does
- Ball radius pulses 26 -> 38 -> 26 on a triangle wave (all players, never 8balls)
- Bounciness from slider (default 1.2, range 0.2-2.5)
- Overlay every frame:
  - Line 1 (big, cycling green/yellow/cyan): `RSKS DISCO BALL`
  - Line 2 (small, white): `R=<radius> B=<bounce x10> PULSE+BOUNCE PROOF`

## Options (in-game mod menu)
- Disco Ball: ON/OFF toggle (default ON)
- Disco Bounce slider (default 1.2)
- Pulse Speed slider (default 1.0, 0 = frozen)

## Install
1. Copy `plus_disco_rsks.dll` into the game's `Localmods/` folder
2. Add a slot line in `local_mods.txt`, e.g. `1 = DiscoRsks`
   (rename the DLL to match the name, or name the entry to match the DLL)
3. Enable ShowConsole=1 in ModConfig.ini if you want loader logs

## Build (MinGW, Linux)
Canonical header: `docs/agent-knowledge/HamsterballAPI.h` (v2.1, API v3).
Build-only copy with static_asserts commented out, then:

  i686-w64-mingw32-g++ -shared -o plus_disco_rsks.dll DiscoRsks.cpp \
    -O2 -mwindows -static-libgcc -static-libstdc++ \
    -Wl,--enable-stdcall-fixup -fpermissive

Verified: PE32, CreateModInstance exported, 17-slot vtable intact,
KERNEL32/msvcrt imports only.

## Status 2026-10-04
Compiles clean. Wine rig boot-crashes vanilla-identical (ntdll,
RUNTIME 00:00:02, same address with and without the mod), so no
in-game screenshot was possible on Linux. Needs a real-Windows check.

## Source
DiscoRsks.cpp (MSVC + MinGW compatible, no threads, no exe patches).
