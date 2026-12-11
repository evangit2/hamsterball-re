/*
 * particle_fx_api.h — how a brain mod asks ParticleFX for particles.
 *
 * The foundry owns balls; ParticleFX owns native bubble visuals.
 * Your mod owns the choreography: resolve the two exports below,
 * retry every game_update until they stick (init order isn't guaranteed),
 * then call ParticleFX_Spawn whenever you want puffs.
 *
 *   HMODULE h = GetModuleHandleA("particle_fx.dll");
 *   particle_spawn_fn sp = (particle_spawn_fn)GetProcAddress(h, "ParticleFX_Spawn");
 *   if (sp) {
 *   particle_req_t r;
 *   r.x = ...; r.y = ...; r.z = ...;   // center
 *   r.count = 3;                        // 1..16 per call
 *   r.spread = 20.0f;                   // XZ scatter radius (0 = exact point)
 *   r.up = 0.0f;                        // height added to y
 *   r.scale = 0.0f;                     // <=0 or NaN = native default (25)
 *   r.life = 0.0f;                      // <=0 or NaN = native random (25..49 ticks)
 *   r.kind = 0;                         // 0 = native bubble, 1 = billboard
 *   r.vx = r.vy = r.vz = 0.0f;          // billboard initial velocity
 *   r.grav = 0.0f;                      // billboard gravity per tick
 *   r.cr = 1.0f; r.cg = 1.0f; r.cb = 1.0f;  // billboard color 0..1
 *   sp(&r);
 *   }
 *
 * Identity is data, same as the foundry: nothing is stamped on the
 * bubbles, the mod keeps no roster. Bubbles live 25..49 ticks natively,
 * so effects are fire-and-forget. Per-tick budget is 24 spawns total
 * (extra calls in a tick return 0 once spent).
 */
#ifndef PARTICLE_FX_API_H
#define PARTICLE_FX_API_H

typedef struct {
    float x, y, z;   /* center of the puff */
    int count;       /* bubbles this call (clamped 1..16) */
    float spread;    /* XZ scatter radius, 0 = exact point */
    float up;        /* height added to y */
    float scale;     /* size: bubble +0x14 write, billboard world diameter */
    float life;      /* ticks alive: bubble +0x18 write, billboard countdown */
    int kind;        /* 0 = native bubble (board-driven), 1 = billboard (mod-drawn) */
    float vx, vy, vz;/* billboard initial velocity */
    float grav;      /* billboard gravity per tick (vy -= grav) */
    float cr, cg, cb;/* billboard color 0..1 */
} particle_req_t;

typedef int (__cdecl *particle_spawn_fn)(const particle_req_t* r);
typedef int (__cdecl *particle_version_fn)(void);

#endif /* PARTICLE_FX_API_H */
