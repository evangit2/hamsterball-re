# BadballFoundry (HB+ v3)

One mod, many badballs. Each `balls/*.ball` file describes a ball type;
add S1 ref points with that name (`NAME`, `NAME1`..`NAME9`) to any level
and each one spawns a native-AI badball tuned by the file.

Shipped types: `8ball` (classic chaser), `cold` (the coldball AI: slows,
freezes via temp_mod, retreats, cold aura), `fire` (fast, burns, never
retreats), `glass` (small ambusher, never chases).

## The AI in a file

`ai=` picks the brain; the rest of the file tunes it. Two brains now:

- chase: the full coldball-style driver (retreat save/restore + speed
  cap). The ball hunts via native chase and the mod meddles with it.
- sentry: no chase meddling at all. It sits HOME, keeps touch/aura/look.
  Pair with `chase_range=0` (glass does this).

Every behavior the coldball mod hardcodes is a knob here:

- chase: `chase_range` / `home_range` / `spin` go straight into the
  loader's `CreateBadBall` (huge range = always comes at you, 0 = sits).
- `maxspeed`: per-frame cap, order-safe trim (0 = native speed).
- touch: edge-triggered. Writes `touch_note`=`touch_value`, rings
  `touch_pulse`, writes `freeze_note`=`freeze_secs`, optionally zeroes
  CHASE (`retreat=1`) so it backs off HOME until thaw. `cooldown`
  ticks of no-retouch after thaw. Contact never spams: 30-tick minimum
  window even with `freeze_secs=0`.
- aura: within `aura_radius` drives `aura_note` = 1-dist/radius, single
  0 on exit so it never stomps other drivers.
- look: `tint_*` diffuse + `emi_*` emission (`emi_on=1` arms it),
  stamped on the ball, same fields the LFL ice driver uses.

## Install

HB+ v3 loader, `Mods/` folder: `badball_foundry.dll` + `balls/` next to
it. Reboot the game after adding files. Log: `foundry.log` next to the
DLL (INIT first, edges only).

## Notes

- Max 12 types per boot; 5 auto stamps (tag pool `0x40,0x20,0x10,0x08,0x80`); a 6th needs an
  explicit `tag=`. Types past the pool go roster-only (no stamp, still
  fully driven) — the foundry's own ball list, not the tag byte, is the
  authority for which balls are ours, so there is no bit cap (12 types
  per boot). The stamp stays as a compat marker: never `1`-`6` (the
  bus ball-type enum); bits 0-2 get rewritten by the global mod's
  volume walks; `0x80` is free because LFL never runs next to the
  foundry. A brain
  mod pins its type's tag in BOTH the `.ball` (`tag=`) and its own
  `#define`; the pool skips pinned values on its own.
- Do NOT run standalone `coldball.dll` next to `cold.ball`: both spawn
  from the same S1 refs and every point gets twins.
- `heat.*` / `glass.*` notes have no consumer yet: they log, and any
  bus mod can pick them up like temp_mod does for `temp.*`.

## Brains are separate mods

The foundry only spawns, looks, and tracks its roster. Behavior lives in brain mods
(see `foundry_api.h`): they call `Foundry_RegisterBrain(tag, tick, ctx)`
— in `init` plus a retry in `game_update`, init order isn't guaranteed —
and the foundry calls `tick` once per live ball per tick instead of its
built-in driver. A brain owns everything about the motion: touch, aura,
caps. No brain registered for a type: the `ai=` fallback drives it, so
balls work with the foundry alone. `runaway` (next door) is the example:
it flees the player and publishes `runaway.near`.

## Build

`build.sh` (MinGW, 17-entry vtable, nocrt — same recipe as coldball).
Ship: `badball_foundry.dll` + `balls/` + this README.
