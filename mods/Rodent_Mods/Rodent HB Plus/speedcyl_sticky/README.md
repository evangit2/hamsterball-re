# SpeedCyl Sticky (HB+)

Makes speed-cylinder touches stick. Default behavior change:

- **Stickiness YES (default):** first touch zeroes the ball's persistent
  velocity on the two axes perpendicular to the cylinder axis (X/Z for
  upright cylinders; gravity on Y is kept). You stop dead against the
  cylinder, gravity holds contact, and the vanilla 10-frame control
  freeze keeps refiring for the whole ~3 s charge — you stay stuck
  until the blast, no matter how you approached.
- **Stickiness NO:** velocity zeroing off, and the vanilla
  `ball+0x808 = 10` freeze write is NOPed. Touch registers you but
  neither stops nor freezes you; the charge → blast still fires
  ~3 s later, exactly like vanilla without the freeze.

## How it works

- One verify-or-skip detour at the touch handler
  (`Pendulum_PlayCollisionSound`, 0x436B70): on ball register it zeroes
  `CollisionMesh+0xCA4/0xCAC` and snaps `prev_pos` to `pos`.
- The freeze toggle patches/restores the 8-byte
  `movl $10, ball+0x808` write at 0x436BFC at runtime.
- Both install lazily from `game_update`. Log: `speedcyl_sticky.log`.

## Install

HB+ loader, `Mods/` folder: `speedcyl_sticky.dll`. Toggle in the mod
options menu: "SpeedCyl Stickiness".

## Build

`./build.sh` (MinGW, 17-entry vtable, nocrt).
