# Level Folders (HB+ v2.1) v01x — by BookwormKevin

Per-level music folders named like the base MESHWORLD file. Drop an audio
file in a level's folder and the game plays it instead of the `.mo3` track.
No file = vanilla music, untouched. Built to leave room for more per-level
stuff later (the folder is the feature, music is just the first use).

## Folders

Inside the game's `Levels/` dir, one folder per base file:

| Race | Board name         | Folder              |
|------|--------------------|---------------------|
| 1    | Board (Warm-Up)    | Levels/Level1/      |
| 2    | Board (Beginner)   | Levels/LevelCascade/|
| 3    | Board (Intermediate)| Levels/Level2/     |
| 4    | Board (Dizzy)      | Levels/Level3/      |
| 5    | Board (Tower)      | Levels/Level4/      |
| 6    | Board (Up)         | Levels/LevelUp/     |
| 7    | Board (Dark)       | Levels/LevelDark/   |
| 8    | Board (Expert)     | Levels/Level5/      |
| 9    | Board (Odd)        | Levels/Level6/      |
| 10   | Board (Toob)       | Levels/Level8/      |
| 11   | Board (Wobbly)     | Levels/Level7/      |
| 12   | Board (Glass)      | Levels/LevelGlass/  |
| 13   | Board (Sky)        | Levels/Level9/      |
| 14   | Board (Master)     | Levels/Level10/     |
| 15   | Board (Impossible) | Levels/LevelImpossible/ |

## Music file

Put ONE of these in the folder (first found wins):

1. `music.wav` (recommended: own output, follows the music slider)
2. `music.ogg` (MCI, needs a working driver)
3. `music.mp3` (MCI, needs a working driver)
4. `music.mo3` (tracker, order 0, via BASS)

Examples:

```
Levels/Level1/music.wav        <- Warm-Up plays this
Levels/LevelDark/music.mp3     <- Neon plays this
Levels/Level8/music.mo3        <- Toob plays this (tracker order 0)
```

Party mode / No-Intro variants resolve to the same folder file. Streams
play at normal speed (no 4x tempo-stretch). Remove the file to go back to
vanilla — no restart needed, it applies on the next level load.

## Install

1. Copy `plus_level_folders.dll` into the game's `Mods\` folder under its
   own name. NEVER rename it to `bass.dll` — the game-root `bass.dll`
   must stay the HB+ proxy.
2. In-game options menu: `Level Folders Music` ON/OFF (default ON).
3. Output goes to the loader console only (set `ShowConsole=1` in
   `ModConfig.ini` so the window appears). No log file is created.

## Build it yourself (Visual Studio)

The game is 32-bit, so you must build x86:

1. Double-click `plus_level_folders.vcxproj` to open it in Visual Studio
   (or: new DLL project, add `plus_level_folders_MSVC.cpp` + `HamsterballAPI.h`).
2. At the top toolbar set the platform to `x86` (Win32), config `Release`.
5. Build -> Build Solution. The output is `plus_level_folders.dll`.
6. Copy that DLL into the game's `Mods\` folder.

`plus_level_folders_MinGW.cpp` (+ `nocrt.h/.cpp`, `hbplus_api.h`) is the
same mod for cross-compiling on Linux: `bash build.sh`.

## Files

- `plus_level_folders_MSVC.cpp` — Visual Studio source (class-based, CRT ok)
- `plus_level_folders.vcxproj` — VS project, double-click to open (x86/Release)
- `plus_level_folders_MinGW.cpp` — MinGW source (17-entry vtable, nocrt)
- `HamsterballAPI.h` — HB+ v2.1 API header (API version 3)
- `hbplus_api.h`, `nocrt.h`, `nocrt.cpp` — MinGW helpers
- `build.sh` — MinGW cross-compile script

## v1 limits

- Stock 15 races only. Custom levels log `unmapped ... vanilla music`.
- One file per folder, no per-song orders.
- Custom music follows the game's music volume slider + fade-in.
- Stream files ignore the party-mode speed multiplier.
