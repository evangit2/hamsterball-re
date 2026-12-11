# ParticleFX (HB+ v4)

Two primitives, one call. Plus named emitter services for ongoing
effects — one for 2D sprites, one for 3D meshes.
Brains choreograph, this mod spawns and draws.

## API (see `particle_fx_api.h`)

```c
HMODULE h = GetModuleHandleA("particle_fx.dll");
particle_spawn_fn sp = (particle_spawn_fn)GetProcAddress(h, "ParticleFX_Spawn");
// retry every game_update until it sticks (init order isn't guaranteed)
particle_req_t r = { x, y, z, count, spread, up, scale, life,
                     kind, vx, vy, vz, grav, cr, cg, cb };
sp(&r);  // returns particles spawned
```

Fields: center xyz, `count` (1..16/call), `spread` (XZ scatter radius,
0 = exact point), `up` (height added to y), `scale`, `life`.
Per-tick budget is 24 spawns total across all callers; extra calls return 0.

## Kinds (`r.kind`)

- `0` = native TarBubble: `op_new(0x1C)` + ctor `0x44FB50` +
  `board+0x3B00`. Board drives + renders. `scale` writes `+0x14`,
  `life` writes `+0x18` (<=0/NaN keeps native: size 25, random 25..49).
  Tar look only.
- `1` = billboard: camera-facing screen quad, mod-owned pool (128),
  integrated per tick (velocity + gravity), alpha-faded by remaining
  life. `scale` = world diameter, `life` = ticks (default 60),
  `vx/vy/vz` + `grav`, color `cr/cg/cb` 0..1. Drawn in `render_apply`
  as TLVERTEX strips (no D3D touch at all unless billboards are live).
  Draws on top (no depth test in v1 — through-wall puffs are visible).

## Example: coldball chase trail

```c
if (st->state == COLD_CHASE && (tick % 3) == 0 && sp) {
    particle_req_t r;
    r.x = ball x; r.y = ball y; r.z = ball z;
    r.count = 1; r.spread = 18.0f; r.up = -10.0f;
    r.scale = 30.0f; r.life = 30.0f;
    r.kind = 1; r.vx = r.vy = r.vz = 0.0f; r.grav = 0.2f;
    r.cr = 0.6f; r.cg = 0.85f; r.cb = 1.0f;
    sp(&r);
}
```

## Emitters (`ParticleFX_Emitter` / `Move` / `Kill`, v3)

```c
fx_emitter_t e = { 24, 45, 3, 2, x, y, z, ballPtr,
                   18.0f, -10.0f, 30.0f,
                   0.6f, 0.85f, 1.0f, 0, 0, 0, 0.2f, "puff.png" };
int id = ParticleFX_Emitter(&e);  // >=1, unlimited, 0 = failed
ParticleFX_Move(id, x, y, z);     // retarget + re-arm (clears follow)
ParticleFX_Kill(id);              // stop (live puffs fade out)
```

Fields in order: `max` (live cap), `life` (ticks), `every` (spawn each
N ticks), `count` (per spawn), `x/y/z` source, `follow` (ball ptr, 0 =
fixed), `spread`, `up`, `size`, `cr/cg/cb`, `vx/vy/vz`, `grav`,
`file` (in `Textures/`, loaded once via the game's own loader).
Emitters pause across board changes until `Move`d — no stale sources.
One-shot `Spawn` still works for bursts; emitters own the ongoing ones.
Emitter ids are heap nodes with no cap — every brain holds its own id.

## 3D mesh particles (`ParticleFX_Mesh` / `Spawn3D` / `Emitter3D`, v4)

```c
int mid = ParticleFX_Mesh("Meshes\\shard");  // >=1, 0 = failed
fx_req3d_t r3 = { 8, x, y, z, 20.0f, 0.0f, 45, 0.35f,
                  0, 0, 0, 0.2f, mid };
ParticleFX_Spawn3D(&r3);
fx_emitter3d_t e3 = { 24, 45, 3, 2, x, y, z, ballPtr,
                      18.0f, 0.0f, 0.35f, 0, 0, 0, 0.2f, mid };
int id3 = ParticleFX_Emitter3D(&e3);  // Move/Kill shared with 2D ids
```

`Mesh` loads a `Meshes\` file once through the game's mesh loader
(slot `*0x4C`, same path as `TarBubble.MESH`). Each live puff is drawn
with the native bubble sequence (`Timer_Init` → scale pose → world pose
→ mesh draw → cleanup, resolved from live vtables every frame).
`size` is the scale knob (`0.35` = native look); `up` shifts the mesh
pivot (`TarBubble.MESH` needs `-60` to match native anchoring).
No custom D3D — zero new render code, just native calls.

## Install

HB+ v3 loader, `Mods/` folder: `particle_fx.dll` next to the brain DLLs.
Reboot after adding. Log: `particle_fx.log` next to the DLL.

## Notes

- Bubble path is native: `op_new(0x1C)` + `0x44FB50` + `board+0x3B00`.
  The board drives and renders bubbles; the mod never touches them again.
  Bubbles are TRUE 3D: the `TarBubble.MESH` file loads at boot through the
  mesh loader (slot `*0x4C`, same table as fanblades/sawblade) into
  `App+0x5A4`, and the render Timer-poses that mesh in world space.
  (Earlier notes calling bubbles sprites were wrong — corrected 2026-12-11.)
- Billboard path is mod-drawn: screen-space TLVERTEX quads in
  `render_apply` (world->screen replicates `Gfx_TransformX/Y`).
  Only TLVERTEX + blend states are touched; all restore to game defaults
  after (no `GetRenderState` — that slot faults). Zero D3D touch unless
  billboards are live.
- Version gate: `ParticleFX_Version` = 4 (v3 emitters, v2 billboards).
- No HamsterBus: direct exports.
