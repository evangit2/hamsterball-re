# bus_pilot (HamsterBus v1 pilot)

The 8-ball touch/spawn mod split into bus citizens inside one DLL.
(one bass.dll per game dir forces this; the split is logical — no module
names another, all talk goes through the bus.)

## Citizens
- BROKER: owns shared mem, forwards wiring.txt routes, rings
  sys.race_reset on new board, reloads wiring.txt every race enter.
- DETECTOR: touch hook 0x406FD1 publishes touch.ratio + touch.touched;
  clears ratio on sys.race_reset.
- SPAWNER: 8-key, gates (>300 crash / <4 log+pos), hold-pin at frozen
  angle, release = AI on + spawn.summoned pulse. Drops ball on reset.
- FX: demo effect proving fan-out (hears fx.log, writes one line).

## Ports
- touch.ratio (LEVEL), touch.touched (PULSE)
- spawn.size (LEVEL), spawn.go (PULSE), spawn.summoned (PULSE)
- fx.log (PULSE in)
- sys.race_reset (broadcast, no route needed)

## Install
1. bass.dll -> game dir (rename original to bass_real.dll first).
2. wiring.txt -> game dir (optional; compiled-in fallback = same 3 routes).
3. Log: bus_pilot.log in game dir.

## Build
```
i686-w64-mingw32-gcc -shared -o bass.dll bus_pilot.c -lwinmm -Wl,--enable-stdcall-fixup -O2 -static -static-libgcc -Wl,--add-stdcall-alias -lm
```
(hambus.h must sit next to bus_pilot.c)

## Test
- Boot OK 37s (bus created, 3 fallback routes, hook=1).
- wiring.txt on rig: 3 routes + fan-out line parsed, hook=1, rig cleaned.
- Parser unit test native: comments/blanks/bad-lines/fan-out/trim all pass.
- In-race (touch/spawn/hold/AI) needs your box: rig can't touch or hold keys.
