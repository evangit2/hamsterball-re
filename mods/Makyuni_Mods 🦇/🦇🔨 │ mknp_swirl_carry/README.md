# mknp_swirl_carry — MERGED into mknp_entities_plus v1az, do not build standalone.

Ball-drag carry driver for native Swirl platforms (`behaviour=Swirl` in
mknp_entities_plus, or any object with the Rotator vtable `0x4D5518`).

## Why it exists

The native Swirl spins itself on any slot, but its built-in carry loop
walks a per-level rider record that only Dizzy-style level init creates.
A Swirl placed on other slots spins without dragging the ball. This mod
replicates the carry mod-side: it reads the platform's own total angle
(`+0x10E4`, the same value the native visual matrix is built from),
diffs it per frame, and rotates balls standing on the platform by exactly
that delta. Same source value, same frame, so the carry matches the
visual by construction. No drift, no double-carry (the native loop
outputs zero for these spawns).

## Install

Drop `mknp_swirl_carry.dll` next to your other HB+ mods (needs
mknp_entities_plus for the Swirl itself). Zero setup: every `0x4D5518`
object in the board update list is carried automatically, any level.

## Tuning (loader UI, live, persists in loader .ini)

- `Swirl Carry` on/off (default on).
- `Swirl Carry radius` (default 150): XZ grab radius around the center.
- `Swirl Carry height` (default 60): |dy| band around platform height.
- `Swirl Carry reverse` (default off): flips orbit direction if the
  default ever reads backwards on your box.

## Log

`mknp_swirl_carry.log` next to the DLL, `INIT Swirl Carry v01a` first
line. Per board: `CARRY: board=... R=... H=... rev=...`; per platform:
first-carry line with the applied delta. No per-frame spam.

## Notes

- Yaw-only carry (Y untouched). Pause freezes the driver.
- Ball exactly at center is unaffected (zero offset, nothing to rotate).
- v01a: first release.
