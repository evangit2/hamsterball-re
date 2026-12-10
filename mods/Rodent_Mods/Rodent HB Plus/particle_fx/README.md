# ParticleFX (HB+ v3)

One mod, one primitive: verified-native TarBubble visuals on demand.
Brains choreograph, this mod spawns.

## API (see `particle_fx_api.h`)

```c
HMODULE h = GetModuleHandleA("particle_fx.dll");
particle_spawn_fn sp = (particle_spawn_fn)GetProcAddress(h, "ParticleFX_Spawn");
// retry every game_update until it sticks (init order isn't guaranteed)
particle_req_t r = { x, y, z, count, spread, up, scale, life };
sp(&r);  // returns bubbles spawned
```

Fields: center xyz, `count` (1..16/call), `spread` (XZ scatter radius,
0 = exact point), `up` (height added to y), `scale` (<=0/NaN = native
default 25), `life` (ticks, <=0/NaN = native random 25..49). Per-tick
budget is 24 spawns total across all callers; extra calls return 0.

## Example: coldball chase trail

```c
if (st->state == COLD_CHASE && (tick % 3) == 0 && sp) {
    particle_req_t r;
    r.x = ball x; r.y = ball y; r.z = ball z;
    r.count = 1; r.spread = 18.0f; r.up = -10.0f;
    r.scale = 12.0f; r.life = 30.0f;
    sp(&r);
}
```

## Install

HB+ v3 loader, `Mods/` folder: `particle_fx.dll` next to the brain DLLs.
Reboot after adding. Log: `particle_fx.log` next to the DLL.

## Notes

- Native path only: `op_new(0x1C)` + `0x44FB50` + `board+0x3B00`.
  The board drives and renders bubbles; the mod never touches them again.
- Tar look only — custom colors/shapes need draw-phase support (not this).
- No HamsterBus: direct exports, version-gated (`ParticleFX_Version` = 1).
