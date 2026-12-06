# key_listener (HB+)

Owns the keyboard. Every tick, each watched key goes on the bus:

- LEVEL note `key.<name>` = 1 while held, 0 when released.
- PULSE bell `key.<name>.hit` rung once on the press edge.

Watched: 8 (+numpad8), E, space, arrows, WASD.

No other mod touches the keyboard directly — they listen here.
Requires nothing; everything else requires this for its keys.

## Ports
- Publishes: key.8/.e/.space/.up/.down/.left/.right/.w/.a/.s/.d
  (LEVEL held state) + the same names with `.hit` (PULSE press edge).

## Install
Copy key_listener.dll into the loader's Mods folder.
Log: key_listener.log (game dir, press edges only).

## Build
./build.sh (MinGW 17-entry vtable, nocrt, canonical v2.1 header).
