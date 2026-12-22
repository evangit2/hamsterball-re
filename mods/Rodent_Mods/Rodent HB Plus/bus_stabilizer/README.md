# bus_stabilizer (HB+ v1)

Seed listener for the level_randomizer handoff. The bus-facing name is
deliberate — the true purpose stays a secret.

## Does

- Polls `race.seed` (LEVEL, float bits = the randomizer's effective
  seed, published at startup) every frame.
- Seed ≠ 61230: does nothing (the randomizer's normal shuffle/chaos
  order stands).
- Seed = 61230: materialises the embedded secret levels to
  `Levels\Secret\secret-{a,b,c,d}.MESHWORLD`, then hijacks the
  per-slot order table — republishing `race.<slot>.content` /
  `.pathhash` / `.path` with the fixed special sequence (secret slots
  at 11–14). While hijacked it re-asserts the table every frame, so
  the randomizer's board-change republish can't stomp it.

## Needs

- `hamsterbus.dll` for the STR channel (secret picks are custom paths).
  Without the carrier, vanilla slots still hijack via content+hash;
  secret slots are declined by global_mod (loud `DECLINED` log).
- `level_randomizer.dll` (v1.9+ publishes `race.seed`).

## Log

`bus_stabilizer.log` next to the DLL (edges only).

## Build

`./build.sh` (MinGW 17-entry vtable, nocrt).
