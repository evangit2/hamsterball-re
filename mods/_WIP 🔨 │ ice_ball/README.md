# Ice Ball

A small Hamsterball mod. Press a key and the ball slides like it is on ice.

## What it does

Tap **SPACE** (or tap/hold the left mouse button) while racing:

- The ground gets very slippery: friction drops from about `0.56` to `0.05`.
- Gravity gets weaker: from `25` to `12`, so jumps feel floaty.

Ice mode lasts up to 4 seconds. Let go early, or wait for it to end, and the
old values come back exactly as they were.

There is a 6 second cooldown between uses (measured from activation). It only
works while you are racing, not after you have finished.

## Controls

| Key | Action |
|---|---|
| Tap `SPACE` | Ice mode on |
| Tap/hold left mouse button | Ice mode on |
| Let go, or wait 4 seconds | Ice mode off, normal grip back |

A fresh tap is needed each time. Holding the key down does not restart ice
mode after it expires.

## Install

This mod is a `bass.dll` proxy. It sits next to the game and passes all
sound calls on to the real BASS library.

1. Find the game's `bass.dll`.
2. Rename it to `bass_real.dll`. Keep it in the same folder.
3. Copy the built mod `bass.dll` into that same folder, next to
   `Hamsterball.exe`.
4. Start the game as normal.

To uninstall: delete the mod `bass.dll` and rename `bass_real.dll`
back to `bass.dll`.

## Build

From the mod folder, with MinGW-w64 for 32-bit Windows:

```sh
i686-w64-mingw32-gcc -shared -o bass.dll ice_ball.c -lwinmm -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc -Wl,--add-stdcall-alias
```

## How to test (hbtestd, slot-a)

1. Run `test_dll_mod` on the built `bass.dll` (target `bass.dll`). It must
   report OK, not a crash.
2. Copy the built `bass.dll` to `slot-a/bass.dll`. Make sure
   `bass_real.dll` is also in `slot-a`. Do not restart with a fps mod.
3. Start the game on slot-a and go to a race.
4. Read the ball's CollisionMesh friction (offset `+0xC68`). It should be
   about `0.56` before you press anything.
5. Tap/hold `SPACE` for about 1.5 seconds. Friction should be about `0.05`
   while held. Gravity (`+0xC78`) should be `12`. The speed limit
   (`+0xC70`) must be unchanged (about `1000`).
6. Let go and wait about 5 seconds. Friction should be back to about
   `0.56`. Take screenshots for before / during / after.

## Known limits

- Only works during a race, and only before the finish.
- 4 seconds max per use, then a 6 second cooldown.
- Only changes two CollisionMesh numbers: friction (`+0xC68`) and gravity
  (`+0xC78`). It does not touch the speed limit at `+0xC70`, and it does not
  change the ball speed stat at `Ball+0x188`.
- It checks the CollisionMesh table (`0x4D8E10`) before writing. If the
  check fails, it skips the writes instead of crashing.
- If the ball cannot be found, nothing happens.
- No log file is written. The only output is a debug message when ice mode
  turns on.
- Built for the original 32-bit game exe only.

## Swarm verdict (hbtestd slot-a, fresh tester)

- Crash test: OK (9.6s, no exit)
- Friction: 0.555 before → 0.050 during SPACE hold → 0.555 after release+7s
- Gravity: 26.0 → 12.0 → 26.0 restored
- Fun: 4/5. Full log: `~/hb-swarm-iceball/VERDICT.md`, `t2/final4.log`
