# ParticleFX Test Driver

Demo mod for `particle_fx` — four effect stations in a ring around the
player ball. Install **both** DLLs (`particle_fx.dll` + this one).

Stations (ring radius 150, +60 up, orbiting the player):

1. **2D spark bursts** — `ParticleFX_Spawn`, kind=1 gold billboards,
   every 150 ticks.
2. **3D bell bursts** — `ParticleFX_Spawn3D` with `Bell.MESH`, every 150
   ticks (offset half-phase).
3. **2D Star emitter** — `ParticleFX_Emitter` with `Star.png`, fixed at
   the level start spot, `Move`d around the ring every tick.
4. **3D Bell emitter** — `ParticleFX_Emitter3D` with `Bell.MESH`,
   `follow` = player ball, `Move`d around the ring every tick.

Log: `particle_fx_test.log` next to the DLL (INIT + setup + first
bursts only).

Note: one-shot `Spawn` kind=1 bursts are flat gold quads (no texture
field on one-shots). The textured `Star.png` look is on the emitter.
If star-shaped one-shot bursts are wanted, that's a kind=2 ask.
