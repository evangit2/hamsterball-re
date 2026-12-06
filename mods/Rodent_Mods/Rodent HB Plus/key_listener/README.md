# key_listener (HB+)

Owns the keyboard. Every tick, each watched key goes on the bus:

- LEVEL note `key.<name>` = 1 while held, 0 when released.
- PULSE bell `key.<name>.hit` rung once on the press edge.
- LEVEL notes `key.1`-`key.6` = per-button slots (up 1, down 2, left 3,
  right 4, space 5, 8 is 6), 1 while held, else 0. Slots stay put
  when bindings change — listen by number, not by name.

Watched: up, down, left, right, space, 8 (+numpad8).

No other mod touches the keyboard directly — they listen here.
Requires nothing; everything else requires this for its keys.

## Rebinding (savegame.txt)
Bindings are save notes, kept by save_keeper:

```
bind.up=200
bind.down=208
bind.left=203
bind.right=205
bind.space=57
bind.8=9
bind.82=72
```

Decimal key codes. Missing lines fall back to the defaults above and
are published back so they land in the file. Re-read regularly, so
edits apply live (no restart).

## Ports
- Publishes: key.up/.down/.left/.right/.space/.8 (LEVEL held state)
  + the same names with `.hit` (PULSE press edge).
- Reads: bind.up/.down/.left/.right/.space/.8 (+bind.82).

## Install
Copy key_listener.dll into the loader's Mods folder (with save_keeper
for persistent rebinds).
Log: key_listener.log (game dir, press edges only).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
